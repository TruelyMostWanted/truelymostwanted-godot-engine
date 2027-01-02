/**************************************************************************/
/*  ron_serializer.cpp                                                    */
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

#include "ron_serializer.h"

#include "ron_emitter.h"
#include "ron_file.h"
#include "ron_forms.h"
#include "ron_marks.h"
#include "ron_parser.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

// What the top of a text holds: the extensions, and the lines `#![type = "..."]` and `#![schema = "..."]` as they are.
struct RONTop {
	uint32_t extensions = 0;
	String attributes;

	String get_text() const { return RONEmitter::get_extension_lines(extensions) + attributes; }
};

enum RONPlainness {
	RON_PLAIN,
	RON_NOT_PLAIN, // Holds an object, a vector or another value the mapper has to change.
	RON_TOO_DEEP, // Or it holds itself.
};

// Whether the emitter can write the value as it is. Then it does not go through the mapper, which turns every key that is no
// String or int into a text and bytes into Base64.
static RONPlainness _ron_get_plainness(const Variant &p_value, int p_depth = 0) {
	switch (p_value.get_type()) {
		case Variant::NIL:
		case Variant::BOOL:
		case Variant::INT:
		case Variant::FLOAT:
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::PACKED_BYTE_ARRAY:
			return RON_PLAIN;
		case Variant::ARRAY:
		case Variant::DICTIONARY:
			break;
		default:
			return RON_NOT_PLAIN;
	}
	if (p_depth > 2 * RONMarks::MAX_DEPTH) { // One bracket of the text is at most two levels of the data.
		return RON_TOO_DEEP;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		for (int i = 0; i < list.size(); i++) {
			const RONPlainness element = _ron_get_plainness(list[i], p_depth + 1);
			if (element != RON_PLAIN) {
				return element;
			}
		}
		return RON_PLAIN;
	}
	const Dictionary dictionary = p_value;
	for (const KeyValue<Variant, Variant> &entry : dictionary) {
		const RONPlainness key = _ron_get_plainness(entry.key, p_depth + 1);
		if (key != RON_PLAIN) {
			return key;
		}
		const RONPlainness value = _ron_get_plainness(entry.value, p_depth + 1);
		if (value != RON_PLAIN) {
			return value;
		}
	}
	return RON_PLAIN;
}

static Ref<DataResult> _ron_make_error(const RONEmitter &p_emitter, const PackedStringArray &p_warnings) {
	return DataResult::create(Variant(), ERR_INVALID_DATA, p_emitter.get_error_message(), 0, 0, p_emitter.get_error_place(), p_warnings);
}

// The error as it is printed, with its place.
static String _ron_get_error_text(const Ref<DataResult> &p_result) {
	const String place = p_result->get_error_variable();
	return place.is_empty() ? p_result->get_error_message() : place + ": " + p_result->get_error_message();
}

// Reads the first bytes of a file, never half a character. `r_all`: that is the whole file. False: it cannot be read.
static bool _ron_read_start(const String &p_path, uint64_t p_max_bytes, String &r_text, bool &r_all) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return false;
	}
	const uint64_t size = MIN(file->get_length(), p_max_bytes);
	r_all = size == file->get_length();
	const Vector<uint8_t> bytes = file->get_buffer(int64_t(size));
	if (uint64_t(bytes.size()) != size) {
		return false;
	}
	int64_t end = bytes.size();
	if (!r_all) {
		while (end > 0 && (bytes[end - 1] & 0xC0) == 0x80) {
			end--;
		}
		end = MAX(end - 1, int64_t(0)); // The first byte of the character.
	}
	return RONFile::decode(bytes, end, r_text);
}

// Takes over what the top of the old file holds. It never stops a save: a top that cannot be read gives a warning.
static void _ron_keep_old_top(const String &p_path, RONTop &r_top, String &r_lost) {
	static constexpr uint64_t START_SIZE = 64 * 1024; // The top is at the start, a large file is not read for it.
	if (!FileAccess::exists(p_path)) {
		return;
	}
	for (const uint64_t size : { START_SIZE, uint64_t(RONFile::MAX_SIZE) }) {
		String text;
		bool all = false;
		if (!_ron_read_start(p_path, size, text, all)) {
			break;
		}
		RONParser::ParseResult old;
		RONParser::parse(text, old);
		// The line of the value is known: everything in front of it was read, whatever is wrong behind it.
		if (old.value_line > 0) {
			r_top.extensions |= old.extensions;
			r_top.attributes = old.attribute_lines;
			return;
		}
		if (all) {
			if (!text.contains("#!")) {
				return; // Nothing at the top that could be lost.
			}
			break;
		}
	}
	r_lost = vformat("The top of the old file \"%s\" could not be read: what it switched on is not in the new file, only what the options say.", p_path);
}

// A value ready to be written.
struct RONPrepared {
	Variant values; // Plain data.
	bool needs_copy = true; // The game may hold a part of it, so another thread needs a copy.
	RONTop top; // Of the options, and of the old file when objects are saved. The writer adds it again.
	String lost; // The warning about the top of the old file.
	Ref<DataResult> unnamed; // The error if the file switches on explicit_struct_names after all. Null: everything has a name.
	PackedStringArray doubts; // What may be missing in the new file. The calls without `try_` print it.
};

// Makes plain data of the value. Own classes get their enums, vectors, names and other fields here. The result holds no value.
// `p_path`: the file it is saved over, empty for a text.
static Ref<DataResult> _ron_prepare(const Variant &p_value, const String &p_path, const Ref<RONOptions> &p_options, RONPrepared &r_prepared) {
	r_prepared.top.extensions = uint32_t(int64_t(p_options->get_extensions()));
	if (_ron_get_plainness(p_value) != RON_NOT_PLAIN) { // Too deep: the emitter tells where.
		r_prepared.values = p_value;
		return DataResult::create(Variant(), OK);
	}
	// What the old file switches on decides whether an object may go without a name.
	if (!p_path.is_empty()) {
		_ron_keep_old_top(p_path, r_prepared.top, r_prepared.lost);
	}
	RONForms forms(p_options, r_prepared.top.extensions);
	r_prepared.needs_copy = false;
	const Ref<DataResult> plain = DataMapper::get_singleton()->to_values_for_save(p_value, p_options->get_mapping(), r_prepared.needs_copy, true, false, &forms);
	if (!plain->is_ok()) {
		return plain;
	}
	String error;
	String place;
	const bool is_explicit = (r_prepared.top.extensions & RONMarks::EXPLICIT_STRUCT_NAMES) != 0;
	if (!forms.get_names().check(is_explicit, error, place, r_prepared.doubts)) {
		return DataResult::create(Variant(), ERR_INVALID_DATA, error, 0, 0, place, plain->get_warnings());
	}
	if (!is_explicit && !p_path.is_empty()) {
		error = forms.get_unnamed_vector();
		PackedStringArray ignored; // The same doubts again.
		if (!error.is_empty() || !forms.get_names().check(true, error, place, ignored)) {
			r_prepared.unnamed = DataResult::create(Variant(), ERR_INVALID_DATA, error, 0, 0, place, plain->get_warnings());
		}
	}
	if (!forms.get_names().is_empty()) {
		r_prepared.top.extensions |= RONMarks::IMPLICIT_SOME; // A variable with 5 may stand for Some(5) in Rust.
	}
	if (!r_prepared.lost.is_empty()) {
		r_prepared.doubts.push_back(r_prepared.lost);
	}
	r_prepared.values = plain->get_value();
	PackedStringArray warnings = plain->get_warnings();
	warnings.append_array(r_prepared.doubts);
	return DataResult::create(Variant(), OK, String(), 0, 0, String(), warnings);
}

// Writes `<path>.tmp` step by step. Without close_temp() the temporary file is removed, the old file is never touched.
class RONFileWriter {
	static constexpr int BUFFER_SIZE = 65536;

	String temp_path;
	Ref<FileAccess> file;
	uint64_t written = 0;
	String buffer;
	RONEmitter emitter;
	RONTop top;
	String known_lost; // Was a warning before.
	String lost;
	Ref<DataResult> unnamed;

	bool _flush() {
		const CharString chars = buffer.utf8();
		buffer = String();
		written += uint64_t(chars.length());
		return file->store_buffer(reinterpret_cast<const uint8_t *>(chars.get_data()), uint64_t(chars.length()));
	}

	Ref<DataResult> _fail_to_write() const {
		return DataResult::create(Variant(), ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", temp_path));
	}

	Ref<DataResult> _open(const String &p_path, const String &p_temp_path) {
		// Only now: since the call an earlier save in the background may have written the file, or its last copy came back.
		_ron_keep_old_top(p_path, top, lost);
		if (lost == known_lost) {
			lost = String();
		}
		if (unnamed.is_valid() && (top.extensions & RONMarks::EXPLICIT_STRUCT_NAMES)) {
			return unnamed;
		}
		emitter = RONEmitter(top.extensions);
		buffer = top.get_text();
		temp_path = p_temp_path;
		Error open_error = OK;
		file = FileAccess::open(temp_path, FileAccess::WRITE, &open_error);
		if (file.is_null()) {
			return DataResult::create(Variant(), pick_file_error(open_error, ERR_FILE_CANT_WRITE), vformat("Cannot open \"%s\" for writing.", temp_path));
		}
		return Ref<DataResult>();
	}

public:
	void set_top(const RONPrepared &p_prepared) {
		top = p_prepared.top;
		known_lost = p_prepared.lost;
		unnamed = p_prepared.unnamed;
	}

	// Writes the next entry of a list, or any other value at once. Null: it went well.
	Ref<DataResult> write_step(const String &p_path, const String &p_temp_path, const Variant &p_value, int64_t &r_done, bool &r_last) {
		const bool is_list = p_value.get_type() == Variant::ARRAY;
		if (file.is_null()) {
			const Ref<DataResult> opened = _open(p_path, p_temp_path);
			if (opened.is_valid()) {
				return opened;
			}
			if (is_list) {
				buffer += '[';
			}
		}
		if (is_list) {
			const Array list = p_value;
			if (r_done < list.size()) {
				if (emitter.write_entry(list, int(r_done), buffer) != OK) {
					return _ron_make_error(emitter, PackedStringArray());
				}
				r_done++;
			}
			r_last = r_done == list.size();
			if (r_last) {
				buffer += list.is_empty() ? "]" : "\n]";
			}
		} else {
			if (emitter.write(p_value, buffer) != OK) {
				return _ron_make_error(emitter, PackedStringArray());
			}
			r_done = 1;
			r_last = true;
		}
		if ((r_last || buffer.length() >= BUFFER_SIZE) && !_flush()) {
			return _fail_to_write();
		}
		if (r_last && FileAccess::close_temp(file, temp_path, written) != OK) {
			return _fail_to_write();
		}
		return Ref<DataResult>();
	}

	String get_lost() const { return lost; }

	~RONFileWriter() {
		if (file.is_valid()) {
			file.unref(); // Windows does not remove an open file.
			DirAccess::remove_absolute(temp_path);
		}
	}
};

// A save in the background: the values are copied inside the call, the worker writes them entry by entry.
class RONWriteFormat : public DataFormat {
	Ref<RONOptions> options;
	RONFileWriter writer;

public:
	virtual Ref<DataResult> copy_values(DataJob &r_job, const Variant &p_value) override {
		RONPrepared prepared;
		const Ref<DataResult> result = _ron_prepare(p_value, r_job.files[0].path, options, prepared);
		if (!result->is_ok()) {
			return result;
		}
		writer.set_top(prepared);
		const Ref<DataResult> copied = take_values(prepared.values, prepared.needs_copy, r_job.values);
		return copied.is_valid() ? copied : result;
	}

	virtual Ref<DataResult> write_step(const DataJob &p_job, int64_t &r_records_done, bool &r_last) override {
		const FileEntry &file = p_job.files[0];
		const Ref<DataResult> failed = writer.write_step(file.path, file.temp_path, p_job.values, r_records_done, r_last);
		if (failed.is_valid() || !r_last || writer.get_lost().is_empty()) {
			return failed;
		}
		return DataResult::create(Variant(), OK, String(), 0, 0, String(), { writer.get_lost() });
	}

	explicit RONWriteFormat(const Ref<RONOptions> &p_options) :
			options(p_options) {}
};

Ref<DataResult> RONSerializer::_save(const String &p_path, const Variant &p_value, const Ref<RONOptions> &p_options, PackedStringArray &r_doubts) {
	if (DataRequests::is_writing(p_path)) {
		return DataResult::create(Variant(), ERR_BUSY, DataRequests::get_busy_message(p_path));
	}
	RONPrepared prepared;
	const Ref<DataResult> plain = _ron_prepare(p_value, p_path, RONOptions::resolve(p_options), prepared);
	if (!plain->is_ok()) {
		return plain;
	}
	const String temp_path = p_path + ".tmp";
	PackedStringArray warnings = plain->get_warnings();
	RONFileWriter writer;
	writer.set_top(prepared);
	int64_t done = 0;
	bool last = false;
	while (!last) {
		const Ref<DataResult> failed = writer.write_step(p_path, temp_path, prepared.values, done, last);
		if (failed.is_valid()) {
			return DataResult::create(Variant(), failed->get_error(), failed->get_error_message(), 0, 0, failed->get_error_variable(), warnings);
		}
	}
	const Error err = FileAccess::replace_with_temp(temp_path, p_path);
	if (err != OK) {
		return DataResult::create(Variant(), err, vformat("Cannot replace \"%s\".", p_path), 0, 0, String(), warnings);
	}
	r_doubts = prepared.doubts;
	if (!writer.get_lost().is_empty()) {
		r_doubts.push_back(writer.get_lost());
		warnings.push_back(writer.get_lost());
	}
	return DataResult::create(Variant(), OK, String(), 0, 0, String(), warnings);
}

static Ref<DataResult> _ron_serialize(const Variant &p_value, const Ref<RONOptions> &p_options, PackedStringArray &r_doubts) {
	RONPrepared prepared;
	const Ref<DataResult> plain = _ron_prepare(p_value, String(), RONOptions::resolve(p_options), prepared);
	if (!plain->is_ok()) {
		return plain;
	}
	String text = prepared.top.get_text();
	RONEmitter emitter(prepared.top.extensions);
	if (emitter.write(prepared.values, text) != OK) {
		return _ron_make_error(emitter, plain->get_warnings());
	}
	r_doubts = prepared.doubts;
	return DataResult::create(text, OK, String(), 0, 0, String(), plain->get_warnings());
}

// One printed warning per call, whatever may be missing.
static void _ron_print_doubts(const PackedStringArray &p_doubts) {
	if (!p_doubts.is_empty()) {
		WARN_PRINT(String(" ").join(p_doubts));
	}
}

Ref<DataResult> RONSerializer::try_serialize(const Variant &p_value, const Ref<RONOptions> &p_options) {
	PackedStringArray doubts;
	return _ron_serialize(p_value, p_options, doubts);
}

String RONSerializer::serialize(const Variant &p_value, const Ref<RONOptions> &p_options) {
	PackedStringArray doubts;
	const Ref<DataResult> result = _ron_serialize(p_value, p_options, doubts);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), String(), _ron_get_error_text(result));
	_ron_print_doubts(doubts);
	return result->get_value();
}

Ref<DataResult> RONSerializer::try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<RONOptions> &p_options) {
	PackedStringArray doubts;
	return _save(p_path, p_value, p_options, doubts);
}

Error RONSerializer::serialize_to_file(const String &p_path, const Variant &p_value, const Ref<RONOptions> &p_options) {
	PackedStringArray doubts;
	const Ref<DataResult> result = _save(p_path, p_value, p_options, doubts);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), _ron_get_error_text(result));
	_ron_print_doubts(doubts);
	return OK;
}

Ref<LoadRequest> RONSerializer::request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<RONOptions> &p_options) {
	const Ref<RONOptions> options = RONOptions::copy_for_request(p_options);
	return DataRequests::start_write(memnew(RONWriteFormat(options)), { p_path }, p_value, options);
}

void RONSerializer::_bind_methods() {
	ClassDB::bind_static_method("RONSerializer", D_METHOD("serialize", "value", "options"), &RONSerializer::serialize, DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONSerializer", D_METHOD("serialize_to_file", "path", "value", "options"), &RONSerializer::serialize_to_file, DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONSerializer", D_METHOD("try_serialize", "value", "options"), &RONSerializer::try_serialize, DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONSerializer", D_METHOD("try_serialize_to_file", "path", "value", "options"), &RONSerializer::try_serialize_to_file, DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONSerializer", D_METHOD("request_serialize_to_file", "path", "value", "options"), &RONSerializer::request_serialize_to_file, DEFVAL(Ref<RONOptions>()));
}
