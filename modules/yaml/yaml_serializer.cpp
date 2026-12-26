/**************************************************************************/
/*  yaml_serializer.cpp                                                   */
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

#include "yaml_serializer.h"

#include "yaml_layout_file.h"
#include "yaml_writer.h"

#include "core/io/data_mapper.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

// A save in the background: the objects become plain values inside the call, the worker writes them record by record.
class YAMLWriteFormat : public DataFormat {
	Ref<YAMLOptions> options;
	Ref<YAMLWriter> writer;

public:
	virtual Ref<DataResult> copy_values(DataJob &r_job, const Variant &p_value) override {
		const Ref<DataResult> mapped = DataMapper::get_singleton()->try_to_values(p_value, options->get_mapping());
		const Ref<DataResult> copied = copy_deep(mapped->get_value(), r_job.values); // A converter may return a dictionary the game still uses.
		return copied.is_valid() ? copied : mapped;
	}

	virtual Ref<DataResult> write_step(const DataJob &p_job, int64_t &r_records_done, bool &r_last) override {
		if (writer.is_null()) {
			writer = YAMLWriter::open_for_request(p_job.files[0].path, options);
		}
		if (p_job.values.get_type() == Variant::ARRAY) {
			const Array records = p_job.values;
			if (r_records_done < records.size() && writer->write_record(records[int(r_records_done)]) == OK) {
				r_records_done++;
			}
			r_last = r_records_done == records.size();
		} else {
			writer->write_document(p_job.values);
			r_records_done = 1;
			r_last = true;
		}
		if (r_last) {
			writer->close_temp();
		}
		return writer->get_error() == OK ? Ref<DataResult>() : DataResult::create(Variant(), writer->get_error(), writer->get_error_message());
	}

	YAMLWriteFormat(const Ref<YAMLOptions> &p_options) :
			options(p_options) {}
};

Ref<DataResult> YAMLSerializer::_serialize(const Variant &p_value, const Ref<YAMLOptions> &p_options, const String *p_path) {
	const Ref<YAMLOptions> options = YAMLOptions::resolve(p_options);
	const Ref<DataResult> mapped = DataMapper::get_singleton()->try_to_values(p_value, options->get_mapping());
	if (!mapped->is_ok()) {
		return mapped;
	}
	const Variant values = mapped->get_value();
	Ref<YAMLWriter> writer = p_path ? YAMLWriter::open(*p_path, options) : YAMLWriter::open_text(options);
	if (writer->get_error() != OK) {
		return DataResult::create(Variant(), writer->get_error(), writer->get_error_message(), 0, 0, String(), mapped->get_warnings());
	}
	if (values.get_type() == Variant::ARRAY) {
		writer->write_records(values);
	} else {
		writer->write_document(values);
	}
	const Error err = writer->close();
	if (err != OK) {
		return DataResult::create(Variant(), err, writer->get_error_message(), 0, 0, String(), mapped->get_warnings());
	}
	return DataResult::create(p_path ? Variant() : Variant(writer->get_text()), OK, String(), 0, 0, String(), mapped->get_warnings());
}

String YAMLSerializer::serialize(const Variant &p_value, const Ref<YAMLOptions> &p_options) {
	const Ref<DataResult> result = _serialize(p_value, p_options, nullptr);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), String(), result->get_error_message());
	return result->get_value();
}

Error YAMLSerializer::serialize_to_file(const String &p_path, const Variant &p_value, const Ref<YAMLOptions> &p_options) {
	const Ref<DataResult> result = _serialize(p_value, p_options, &p_path);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), result->get_error_message());
	return OK;
}

Ref<DataResult> YAMLSerializer::try_serialize(const Variant &p_value, const Ref<YAMLOptions> &p_options) {
	return _serialize(p_value, p_options, nullptr);
}

Ref<DataResult> YAMLSerializer::try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<YAMLOptions> &p_options) {
	return _serialize(p_value, p_options, &p_path);
}

Ref<LoadRequest> YAMLSerializer::request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<YAMLOptions> &p_options) {
	const Ref<YAMLOptions> options = YAMLOptions::copy_for_request(p_options);
	return DataRequests::start_write(memnew(YAMLWriteFormat(options)), { p_path }, p_value, options);
}

Error YAMLSerializer::save_layout(const String &p_data_path, const Ref<DataLayout> &p_layout, const String &p_table) {
	const Ref<DataResult> result = YAMLLayoutFile::save(p_data_path, p_layout, p_table);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), result->get_error_message());
	return OK;
}

Ref<DataResult> YAMLSerializer::try_save_layout(const String &p_data_path, const Ref<DataLayout> &p_layout, const String &p_table) {
	return YAMLLayoutFile::save(p_data_path, p_layout, p_table);
}

String YAMLSerializer::get_layout_path(const String &p_data_path, const String &p_table) {
	return YAMLLayoutFile::get_path(p_data_path, p_table);
}

void YAMLSerializer::_bind_methods() {
	ClassDB::bind_static_method("YAMLSerializer", D_METHOD("serialize", "value", "options"), &YAMLSerializer::serialize, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLSerializer", D_METHOD("serialize_to_file", "path", "value", "options"), &YAMLSerializer::serialize_to_file, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLSerializer", D_METHOD("try_serialize", "value", "options"), &YAMLSerializer::try_serialize, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLSerializer", D_METHOD("try_serialize_to_file", "path", "value", "options"), &YAMLSerializer::try_serialize_to_file, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLSerializer", D_METHOD("request_serialize_to_file", "path", "value", "options"), &YAMLSerializer::request_serialize_to_file, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLSerializer", D_METHOD("save_layout", "data_path", "layout", "table"), &YAMLSerializer::save_layout, DEFVAL(String()));
	ClassDB::bind_static_method("YAMLSerializer", D_METHOD("try_save_layout", "data_path", "layout", "table"), &YAMLSerializer::try_save_layout, DEFVAL(String()));
	ClassDB::bind_static_method("YAMLSerializer", D_METHOD("get_layout_path", "data_path", "table"), &YAMLSerializer::get_layout_path, DEFVAL(String()));
}
