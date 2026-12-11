/**************************************************************************/
/*  yaml_request.cpp                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "yaml_request.h"

#include "core/io/data_mapper.h"
#include "core/object/callable_mp.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"

static constexpr int PROGRESS_UNITS = 1000;

Ref<LoadRequest> YAMLRequestJob::start_read(const String &p_path, const Variant &p_target, const Ref<YAMLOptions> &p_options) {
	Ref<YAMLRequestJob> job;
	job.instantiate();
	job->kind = KIND_READ;
	job->path = p_path;
	job->target = p_target;
	job->options = YAMLOptions::copy_for_request(p_options);
	job->request = LoadRequest::create_custom("deserialize", PROGRESS_UNITS);
	running.push_back(job);
	job->request->start();
	job->_schedule();
	return job->request;
}

Ref<LoadRequest> YAMLRequestJob::start_write(const String &p_path, const Variant &p_value, const Ref<YAMLOptions> &p_options) {
	Ref<YAMLRequestJob> job;
	job.instantiate();
	job->kind = KIND_WRITE;
	job->path = p_path;
	job->target = p_value;
	job->options = YAMLOptions::copy_for_request(p_options);
	job->request = LoadRequest::create_custom("serialize", PROGRESS_UNITS);
	running.push_back(job);
	job->request->start();
	job->_schedule();
	return job->request;
}

void YAMLRequestJob::cancel_all() {
	running.clear();
}

void YAMLRequestJob::_schedule() {
	SceneTree *tree = SceneTree::get_singleton();
	if (tree == nullptr) {
		// No frames (a test, a tool): run to the end now.
		while (!done) {
			_step();
		}
		return;
	}
	tree->connect("process_frame", callable_mp(this, &YAMLRequestJob::_step), CONNECT_ONE_SHOT);
}

void YAMLRequestJob::_step() {
	const Ref<YAMLRequestJob> keep_alive(this);
	if (done) {
		return;
	}
	if (request->get_state() == LoadRequest::STATE_CANCELED) {
		done = true;
		if (reader.is_valid()) {
			reader->close();
		}
		running.erase(Ref<YAMLRequestJob>(this));
		return;
	}
	if (_run_slice()) {
		return;
	}
	if (SceneTree::get_singleton() != nullptr) {
		_schedule();
	}
}

// True when the job ended in this slice.
bool YAMLRequestJob::_run_slice() {
	return kind == KIND_READ ? _read_slice() : _write_slice();
}

void YAMLRequestJob::_end(const Ref<DataResult> &p_result) {
	done = true;
	if (reader.is_valid()) {
		reader->close();
	}
	const Error err = p_result->get_error();
	request->finish(err, p_result);
	running.erase(Ref<YAMLRequestJob>(this));
}

void YAMLRequestJob::_report_progress(int64_t p_position, int64_t p_size) {
	const int64_t units = p_size > 0 ? MIN(int64_t(PROGRESS_UNITS - 1), p_position * PROGRESS_UNITS / p_size) : 0;
	if (units > reported) {
		request->complete_unit(int(units - reported));
		reported = units;
	}
}

bool YAMLRequestJob::_read_slice() {
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	if (phase == 0) {
		reader = YAMLReader::open(path, options);
		if (reader->get_error() != OK) {
			_end(reader->get_result());
			return true;
		}
		phase = 1;
		if (target.get_type() == Variant::ARRAY && reader->is_list()) {
			const Array array = target;
			if (array.is_typed() && array.get_typed_builtin() == Variant::OBJECT) {
				const Ref<Script> script = array.get_typed_script();
				stream_type = script.is_valid() ? Variant(script) : Variant(String(array.get_typed_class_name()));
				streaming = true;
				Array typed_target = target;
				typed_target.clear();
			}
		}
		if (OS::get_singleton()->get_ticks_usec() - start > SLICE_USEC) {
			return false;
		}
	}
	if (phase == 1 && !streaming && !reader->is_list()) {
		// A single value (top object or named entry) is the only record.
		if (!reader->read_document(single)) {
			_end(reader->get_result());
			return true;
		}
		phase = 2;
		return false;
	}
	if (phase == 1) {
		while (!reader->is_eof()) {
			const Variant record = reader->read_record();
			if (reader->get_error() != OK) {
				_end(reader->get_result());
				return true;
			}
			if (streaming) {
				const Ref<DataResult> built = DataMapper::get_singleton()->try_from_values(record, stream_type, options->get_mapping());
				if (!built->is_ok()) {
					_end(DataResult::create(Variant(), built->get_error(), built->get_error_message(), built->get_error_line() > 0 ? built->get_error_line() : reader->get_line(), built->get_error_column(), built->get_error_variable(), warnings));
					return true;
				}
				warnings.append_array(built->get_warnings());
				Array typed_target = target;
				typed_target.push_back(built->get_value());
			} else {
				plain.push_back(record);
			}
			if (OS::get_singleton()->get_ticks_usec() - start > SLICE_USEC) {
				_report_progress(reader->get_record_index(), reader->get_record_count());
				return false;
			}
		}
		phase = 2;
		return false;
	}
	// The last slice: build the target from the plain values.
	warnings.append_array(reader->get_warnings());
	if (streaming) {
		_end(DataResult::create(target, OK, String(), 0, 0, String(), warnings));
		return true;
	}
	const Variant values = reader->is_list() ? Variant(plain) : single;
	const Ref<DataResult> into = DataMapper::get_singleton()->try_from_values_into(values, target, options->get_mapping());
	if (!into->is_ok()) {
		_end(DataResult::create(Variant(), into->get_error(), into->get_error_message(), into->get_error_line(), into->get_error_column(), into->get_error_variable(), warnings));
		return true;
	}
	warnings.append_array(into->get_warnings());
	_end(DataResult::create(target, OK, String(), 0, 0, String(), warnings));
	return true;
}

bool YAMLRequestJob::_write_slice() {
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	if (phase == 0) {
		const Ref<DataResult> mapped = DataMapper::get_singleton()->try_to_values(target, options->get_mapping());
		if (!mapped->is_ok()) {
			_end(mapped);
			return true;
		}
		warnings = mapped->get_warnings();
		writer = YAMLWriter::open(path, options);
		if (writer->get_error() != OK) {
			_end(DataResult::create(Variant(), writer->get_error(), writer->get_error_message(), 0, 0, String(), warnings));
			return true;
		}
		const Variant values = mapped->get_value();
		if (values.get_type() == Variant::ARRAY) {
			write_records = values;
			phase = 1;
			return false;
		}
		writer->write_document(values);
		phase = 2;
		return false;
	}
	if (phase == 1) {
		while (write_index < write_records.size()) {
			if (writer->write_record(write_records[write_index++]) != OK) {
				_end(DataResult::create(Variant(), writer->get_error(), writer->get_error_message(), 0, 0, String(), warnings));
				return true;
			}
			if (OS::get_singleton()->get_ticks_usec() - start > SLICE_USEC) {
				_report_progress(write_index, write_records.size());
				return false;
			}
		}
		phase = 2;
		return false;
	}
	const Error err = writer->close();
	if (err != OK) {
		_end(DataResult::create(Variant(), err, writer->get_error_message(), 0, 0, String(), warnings));
		return true;
	}
	_end(DataResult::create(Variant(), OK, String(), 0, 0, String(), warnings));
	return true;
}
