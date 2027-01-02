/**************************************************************************/
/*  bson_serializer.cpp                                                   */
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

#include "bson_serializer.h"

#include "bson_record.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

// One save, at once or in the background: the value becomes a list of plain records first, then one record per step is written.
class BSONWriteFormat : public DataFormat {
	Ref<BSONOptions> options;
	String place; // The start of an error.
	bool is_value_list = false; // Each value of the list goes into a record of its own.
	bool is_encoded = false; // The records are bytes already.
	LocalVector<uint8_t> record_bytes;
	Ref<FileAccess> file;
	int64_t written = 0;

	Ref<DataResult> _fail(const BSONRecord::Report &p_report) const {
		return DataResult::create(Variant(), p_report.error, place + p_report.message, int(MIN(p_report.record, int64_t(INT32_MAX))), 0, p_report.field);
	}
	Ref<DataResult> _fail_mapping(const Ref<DataResult> &p_mapped, bool p_is_list) const;
	static bool _is_record(const Variant &p_source, const Variant &p_plain);
	Ref<DataResult> _check_records(const Variant &p_source, const Array &p_records);

public:
	// The plain records of a value, or an error. `r_needs_copy`: the game may still hold a part of them.
	Ref<DataResult> take_records(const Variant &p_value, Array &r_records, bool &r_needs_copy);
	// The bytes of one record in `record_bytes`.
	Ref<DataResult> encode_record(const Array &p_records, int64_t p_index);
	const LocalVector<uint8_t> &get_record_bytes() const { return record_bytes; }

	virtual Ref<DataResult> copy_values(DataJob &r_job, const Variant &p_value) override;
	virtual Ref<DataResult> write_step(const DataJob &p_job, int64_t &r_records_done, bool &r_last) override;
	bool has_open_file() const { return file.is_valid(); }

	BSONWriteFormat(const Ref<BSONOptions> &p_options, const String &p_path) :
			options(p_options), place(p_path.is_empty() ? String("Saving BSON failed: ") : vformat("Saving \"%s\" failed: ", p_path)) {}
};

// The mapper names a place from the top of the value, `[2].weapon.owner`: the first index of a list is the record.
Ref<DataResult> BSONWriteFormat::_fail_mapping(const Ref<DataResult> &p_mapped, bool p_is_list) const {
	BSONRecord::Report report;
	report.error = p_mapped->get_error();
	report.field = p_mapped->get_error_variable();
	const int end = report.field.find_char(']');
	if (p_is_list && report.field.begins_with("[") && end > 0) {
		report.record = report.field.substr(1, end - 1).to_int() + 1;
		report.field = report.field.substr(end + 1).trim_prefix(".");
	}
	report.message = vformat("Record %d", report.record);
	if (!report.field.is_empty()) {
		report.message += vformat(", field \"%s\"", report.field);
	}
	report.message += ": " + p_mapped->get_error_message();
	return _fail(report);
}

// Only an object and a Dictionary are records. `null`, a mark and a value with parts are plain values: the mapper writes a Vector2
// as a Dictionary too, and a Color as one or as a text.
bool BSONWriteFormat::_is_record(const Variant &p_source, const Variant &p_plain) {
	const bool can_be = p_source.get_type() == Variant::OBJECT || p_source.get_type() == Variant::DICTIONARY;
	return can_be && p_plain.get_type() == Variant::DICTIONARY && !BSONRecord::is_mark(p_plain);
}

// A list holds records only, or plain values only.
Ref<DataResult> BSONWriteFormat::_check_records(const Variant &p_source, const Array &p_records) {
	const bool is_packed = p_source.get_type() != Variant::ARRAY && p_source.get_type() != Variant::OBJECT;
	// The list of a converter has no other source than itself.
	const Array sources = p_source.get_type() == Variant::ARRAY ? Array(p_source) : p_records;
	for (int i = 0; i < p_records.size(); i++) {
		const Variant &entry = p_records[i];
		const bool is_value = is_packed || !_is_record(sources[i], entry);
		if (i == 0) {
			is_value_list = is_value;
		} else if (is_value != is_value_list) {
			BSONRecord::Report report;
			report.error = ERR_INVALID_DATA;
			report.record = int64_t(i) + 1;
			report.message = vformat("Record %d: It is a %s, the entries before it are %s. A list holds either records or plain values.", report.record, is_value ? "plain value" : "record", is_value ? "records" : "plain values");
			return _fail(report);
		}
	}
	return Ref<DataResult>();
}

Ref<DataResult> BSONWriteFormat::take_records(const Variant &p_value, Array &r_records, bool &r_needs_copy) {
	const Ref<DataResult> mapped = DataMapper::get_singleton()->to_values_for_save(p_value, options->get_mapping(), r_needs_copy, true, true);
	if (!mapped->is_ok()) {
		return _fail_mapping(mapped, p_value.get_type() == Variant::ARRAY);
	}
	const Variant values = mapped->get_value();
	if (values.get_type() == Variant::ARRAY) {
		r_records = values;
		const Ref<DataResult> failure = _check_records(p_value, r_records);
		return failure.is_valid() ? failure : mapped;
	}
	if (!_is_record(p_value, values)) {
		BSONRecord::Report report;
		report.error = ERR_INVALID_DATA;
		report.record = 0;
		report.message = "A plain value alone is no record. Save an object, a Dictionary or a list.";
		return _fail(report);
	}
	r_records = Array{ values };
	return mapped;
}

Ref<DataResult> BSONWriteFormat::encode_record(const Array &p_records, int64_t p_index) {
	Dictionary record;
	if (is_value_list) {
		record[BSONSerializer::VALUE_FIELD] = p_records[int(p_index)];
	} else {
		record = p_records[int(p_index)];
	}
	BSONRecord::Report report;
	report.record = p_index + 1;
	return BSONRecord::write(record, report, record_bytes) == OK ? Ref<DataResult>() : _fail(report);
}

Ref<DataResult> BSONWriteFormat::copy_values(DataJob &r_job, const Variant &p_value) {
	if (r_job.files[0].path.is_empty()) {
		return DataResult::create(Variant(), ERR_FILE_CANT_WRITE, place + "The path is empty.");
	}
	Array records;
	bool needs_copy = false;
	const Ref<DataResult> taken = take_records(p_value, records, needs_copy);
	if (!taken->is_ok()) {
		return taken;
	}
	if (needs_copy) {
		// The bytes are the copy: `copy_deep()` ends at 100 levels, a record may have 512.
		Array encoded;
		for (int i = 0; i < records.size(); i++) {
			const Ref<DataResult> failure = encode_record(records, i);
			if (failure.is_valid()) {
				return failure;
			}
			PackedByteArray bytes;
			bytes.append_array(Span<uint8_t>(record_bytes.ptr(), record_bytes.size()));
			encoded.push_back(bytes);
		}
		records = encoded;
		is_encoded = true;
	}
	r_job.values = records;
	return taken;
}

Ref<DataResult> BSONWriteFormat::write_step(const DataJob &p_job, int64_t &r_records_done, bool &r_last) {
	const String &temp_path = p_job.files[0].temp_path;
	if (file.is_null()) {
		Error open_error = OK;
		file = FileAccess::open(temp_path, FileAccess::WRITE, &open_error);
		if (file.is_null()) {
			return DataResult::create(Variant(), pick_file_error(open_error, ERR_FILE_CANT_WRITE), place + vformat("Cannot open \"%s\" for writing.", temp_path));
		}
	}
	const Array records = p_job.values;
	if (r_records_done < records.size()) {
		if (is_encoded) {
			const PackedByteArray bytes = records[int(r_records_done)];
			file->store_buffer(bytes.ptr(), bytes.size());
			written += bytes.size();
		} else {
			const Ref<DataResult> failure = encode_record(records, r_records_done);
			if (failure.is_valid()) {
				return failure;
			}
			file->store_buffer(record_bytes.ptr(), record_bytes.size());
			written += record_bytes.size();
		}
		r_records_done++;
	}
	r_last = r_records_done == records.size();
	if (r_last) {
		const Error err = FileAccess::close_temp(file, temp_path, written);
		if (err != OK) {
			return DataResult::create(Variant(), err, place + vformat("Cannot write \"%s\".", temp_path));
		}
	}
	return Ref<DataResult>();
}

// The steps of the background save, all at once. The target is replaced in the last one.
static Ref<DataResult> _bson_to_file(const String &p_path, const Variant &p_value, const Ref<BSONOptions> &p_options) {
	if (DataRequests::is_writing(p_path)) {
		return DataResult::create(Variant(), ERR_BUSY, DataRequests::get_busy_message(p_path));
	}
	DataJob job;
	job.files.push_back({ p_path, p_path + ".tmp" });
	Ref<DataResult> failure;
	Ref<DataResult> taken;
	bool is_cut = false; // An unfinished temporary file is left.
	{
		BSONWriteFormat format(BSONOptions::resolve(p_options), p_path);
		taken = format.copy_values(job, p_value);
		if (!taken->is_ok()) {
			return taken;
		}
		const Error err = FileAccess::restore_temp(job.files[0].temp_path, p_path);
		if (err != OK) {
			return DataResult::create(Variant(), err, vformat("Cannot write \"%s\".", p_path));
		}
		int64_t records_done = 0;
		bool last = false;
		while (!last && failure.is_null()) {
			failure = format.write_step(job, records_done, last);
		}
		if (failure.is_null()) {
			failure = format.commit_write(job);
		}
		is_cut = format.has_open_file();
	}
	if (is_cut) {
		FileAccess::remove_temp(job.files[0].temp_path);
	}
	return failure.is_valid() ? failure : DataResult::create(Variant(), OK, String(), 0, 0, String(), taken->get_warnings());
}

static Ref<DataResult> _bson_to_bytes(const Variant &p_value, const Ref<BSONOptions> &p_options) {
	BSONWriteFormat format(BSONOptions::resolve(p_options), String());
	Array records;
	bool needs_copy = false; // Not used: nothing runs beside this call.
	const Ref<DataResult> taken = format.take_records(p_value, records, needs_copy);
	if (!taken->is_ok()) {
		return taken;
	}
	PackedByteArray bytes;
	for (int i = 0; i < records.size(); i++) {
		const Ref<DataResult> failure = format.encode_record(records, i);
		if (failure.is_valid()) {
			return failure;
		}
		bytes.append_array(Span<uint8_t>(format.get_record_bytes().ptr(), format.get_record_bytes().size()));
	}
	return DataResult::create(bytes, OK, String(), 0, 0, String(), taken->get_warnings());
}

// A warning of the mapper while saving is a value that is lost: one line per call.
static void _bson_print_warnings(const Ref<DataResult> &p_result) {
	const PackedStringArray warnings = p_result->get_warnings();
	if (!warnings.is_empty()) {
		WARN_PRINT(vformat("Saving BSON: %s%s.", warnings[0], warnings.size() > 1 ? vformat(", and %d more", warnings.size() - 1) : String()));
	}
}

PackedByteArray BSONSerializer::serialize(const Variant &p_value, const Ref<BSONOptions> &p_options) {
	const Ref<DataResult> result = _bson_to_bytes(p_value, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), PackedByteArray(), result->get_error_message());
	_bson_print_warnings(result);
	return result->get_value();
}

Error BSONSerializer::serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BSONOptions> &p_options) {
	const Ref<DataResult> result = _bson_to_file(p_path, p_value, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), result->get_error_message());
	_bson_print_warnings(result);
	return OK;
}

Ref<DataResult> BSONSerializer::try_serialize(const Variant &p_value, const Ref<BSONOptions> &p_options) {
	return _bson_to_bytes(p_value, p_options);
}

Ref<DataResult> BSONSerializer::try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BSONOptions> &p_options) {
	return _bson_to_file(p_path, p_value, p_options);
}

Ref<LoadRequest> BSONSerializer::request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BSONOptions> &p_options) {
	const Ref<BSONOptions> options = BSONOptions::copy_for_request(p_options);
	return DataRequests::start_write(memnew(BSONWriteFormat(options, p_path)), { p_path }, p_value, options);
}

void BSONSerializer::_bind_methods() {
	ClassDB::bind_static_method("BSONSerializer", D_METHOD("serialize", "value", "options"), &BSONSerializer::serialize, DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONSerializer", D_METHOD("serialize_to_file", "path", "value", "options"), &BSONSerializer::serialize_to_file, DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONSerializer", D_METHOD("try_serialize", "value", "options"), &BSONSerializer::try_serialize, DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONSerializer", D_METHOD("try_serialize_to_file", "path", "value", "options"), &BSONSerializer::try_serialize_to_file, DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONSerializer", D_METHOD("request_serialize_to_file", "path", "value", "options"), &BSONSerializer::request_serialize_to_file, DEFVAL(Ref<BSONOptions>()));
}
