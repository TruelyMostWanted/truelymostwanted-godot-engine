/**************************************************************************/
/*  toon_serializer.cpp                                                   */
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

#include "toon_serializer.h"

#include "toon_writer.h"

#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

// A save in the background: the objects become plain values inside the call. The worker, or the frame on the Web, takes them one by
// one, first for the header, then for the rows.
class TOONWriteFormat : public DataFormat {
	Ref<TOONOptions> options;
	Ref<TOONWriter> writer;
	int added = 0;

public:
	virtual Ref<DataResult> copy_values(DataJob &r_job, const Variant &p_value) override {
		bool needs_copy = false;
		const Ref<DataResult> plain = TOONWriter::to_plain(p_value, options, needs_copy);
		if (!plain->is_ok()) {
			return plain;
		}
		const Ref<DataResult> copied = take_values(plain->get_value(), needs_copy, r_job.values);
		return copied.is_valid() ? copied : plain;
	}

	virtual Ref<DataResult> write_step(const DataJob &p_job, int64_t &r_records_done, bool &r_last) override {
		if (writer.is_null()) {
			writer = TOONWriter::open_for_request(p_job.files[0].path, options);
			if (p_job.values.get_type() != Variant::ARRAY) {
				writer->set_value(p_job.values);
			}
		}
		if (p_job.values.get_type() == Variant::ARRAY) {
			const Array records = p_job.values;
			if (added < records.size() && writer->get_error() == OK) {
				writer->add_record(records[added]);
				added++;
				return writer->get_error() == OK ? Ref<DataResult>() : writer->get_result();
			}
		}
		if (writer->write_next(r_records_done, r_last) == OK && r_last && writer->close_temp() == OK) {
			writer->print_lost("TOONSerializer"); // A request prints the line of a call without `try_`.
		}
		return writer->get_error() != OK || r_last ? writer->get_result() : Ref<DataResult>();
	}

	TOONWriteFormat(const Ref<TOONOptions> &p_options) :
			options(p_options) {}
};

// The result of a call without a request. `p_print`: for the calls without `try_`.
static Ref<DataResult> _toon_serialize(const Variant &p_value, const Ref<TOONOptions> &p_options, const String *p_path, bool p_print) {
	const Ref<TOONOptions> options = TOONOptions::resolve(p_options);
	bool needs_copy = false; // Written before the call returns.
	const Ref<DataResult> plain = TOONWriter::to_plain(p_value, options, needs_copy);
	Ref<DataResult> result = plain;
	if (plain->is_ok()) {
		const Ref<TOONWriter> writer = p_path != nullptr ? TOONWriter::open(*p_path, options) : TOONWriter::open_text(options);
		const Variant values = plain->get_value();
		if (values.get_type() == Variant::ARRAY) {
			const Array records = values;
			for (int i = 0; i < records.size() && writer->add_record(records[i]) == OK; i++) {
			}
		} else {
			writer->set_value(values);
		}
		writer->finish();
		result = writer->get_result(p_path != nullptr ? Variant() : Variant(writer->get_text()));
		PackedStringArray warnings = plain->get_warnings();
		if (!warnings.is_empty()) {
			warnings.append_array(result->get_warnings());
			result->set_data(result->get_value(), result->get_error(), result->get_error_message(), result->get_error_variable(), warnings);
		}
		if (p_print && result->is_ok()) {
			writer->print_lost("TOONSerializer");
		}
	}
	if (p_print && !result->is_ok()) {
		const String variable = result->get_error_variable();
		const String message = result->get_error_message();
		ERR_PRINT("TOONSerializer: " + message + (variable.is_empty() || message.contains(variable) ? String() : vformat(" (variable \"%s\")", variable)));
	}
	return result;
}

String TOONSerializer::serialize(const Variant &p_value, const Ref<TOONOptions> &p_options) {
	const Ref<DataResult> result = _toon_serialize(p_value, p_options, nullptr, true);
	return result->is_ok() ? String(result->get_value()) : String();
}

Error TOONSerializer::serialize_to_file(const String &p_path, const Variant &p_value, const Ref<TOONOptions> &p_options) {
	return _toon_serialize(p_value, p_options, &p_path, true)->get_error();
}

Ref<DataResult> TOONSerializer::try_serialize(const Variant &p_value, const Ref<TOONOptions> &p_options) {
	return _toon_serialize(p_value, p_options, nullptr, false);
}

Ref<DataResult> TOONSerializer::try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<TOONOptions> &p_options) {
	return _toon_serialize(p_value, p_options, &p_path, false);
}

Ref<LoadRequest> TOONSerializer::request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<TOONOptions> &p_options) {
	const Ref<TOONOptions> options = TOONOptions::copy_for_request(p_options);
	return DataRequests::start_write(memnew(TOONWriteFormat(options)), { p_path }, p_value, options);
}

void TOONSerializer::_bind_methods() {
	ClassDB::bind_static_method("TOONSerializer", D_METHOD("serialize", "value", "options"), &TOONSerializer::serialize, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONSerializer", D_METHOD("serialize_to_file", "path", "value", "options"), &TOONSerializer::serialize_to_file, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONSerializer", D_METHOD("try_serialize", "value", "options"), &TOONSerializer::try_serialize, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONSerializer", D_METHOD("try_serialize_to_file", "path", "value", "options"), &TOONSerializer::try_serialize_to_file, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONSerializer", D_METHOD("request_serialize_to_file", "path", "value", "options"), &TOONSerializer::request_serialize_to_file, DEFVAL(Ref<TOONOptions>()));
}
