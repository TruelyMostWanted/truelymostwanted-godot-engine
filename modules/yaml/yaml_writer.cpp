/**************************************************************************/
/*  yaml_writer.cpp                                                       */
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

#include "yaml_writer.h"

#include "core/io/dir_access.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

namespace {

// The key of a top entry line, or false when the line is no `key:` line at indent 0.
bool _top_key(const String &p_line, String &r_key) {
	if (p_line.is_empty()) {
		return false;
	}
	const char32_t first = p_line[0];
	if (first == ' ' || first == '\t' || first == '#' || first == '%' || first == '?') {
		return false;
	}
	if (first == '-' && (p_line.length() == 1 || p_line[1] == ' ' || (p_line.length() >= 3 && p_line.begins_with("---")))) {
		return false;
	}
	if (p_line.begins_with("...")) {
		return false;
	}
	int i = 0;
	String key;
	if (first == '"' || first == '\'') {
		i = 1;
		bool closed = false;
		while (i < p_line.length()) {
			const char32_t c = p_line[i];
			if (first == '"' && c == '\\' && i + 1 < p_line.length()) {
				key += p_line[i + 1];
				i += 2;
				continue;
			}
			if (c == first) {
				if (first == '\'' && i + 1 < p_line.length() && p_line[i + 1] == '\'') {
					key += '\'';
					i += 2;
					continue;
				}
				closed = true;
				i++;
				break;
			}
			key += c;
			i++;
		}
		if (!closed) {
			return false;
		}
		while (i < p_line.length() && p_line[i] == ' ') {
			i++;
		}
		if (i >= p_line.length() || p_line[i] != ':') {
			return false;
		}
		r_key = key;
		return true;
	}
	for (; i < p_line.length(); i++) {
		if (p_line[i] == ':' && (i + 1 == p_line.length() || p_line[i + 1] == ' ' || p_line[i + 1] == '\t')) {
			r_key = p_line.substr(0, i).strip_edges();
			return true;
		}
		if (p_line[i] == '#' && i > 0 && p_line[i - 1] == ' ') {
			return false;
		}
	}
	return false;
}

// Whether the lines hold an anchor (`&name` at the start of a node, outside quotes).
bool _has_anchor(const Vector<String> &p_lines, int p_from, int p_to) {
	for (int l = p_from; l < p_to; l++) {
		const String &line = p_lines[l];
		char32_t quote = 0;
		for (int i = 0; i < line.length(); i++) {
			const char32_t c = line[i];
			if (quote != 0) {
				if (c == '\\' && quote == '"') {
					i++;
				} else if (c == quote) {
					quote = 0;
				}
				continue;
			}
			if (c == '#' && (i == 0 || line[i - 1] == ' ')) {
				break;
			}
			if ((c == '"' || c == '\'') && (i == 0 || line[i - 1] == ' ' || line[i - 1] == '[' || line[i - 1] == '{' || line[i - 1] == ',')) {
				quote = c;
				continue;
			}
			if (c == '&' && (i == 0 || line[i - 1] == ' ' || line[i - 1] == '[' || line[i - 1] == '{') && i + 1 < line.length() && line[i + 1] != ' ') {
				return true;
			}
		}
	}
	return false;
}

} // namespace

void YAMLWriter::_put(const String &p_text) {
	const CharString chars = p_text.utf8();
	for (int i = 0; i < chars.length(); i++) {
		buffer.push_back(uint8_t(chars[i]));
	}
	if (!text_mode && buffer.size() >= BUFFER_SIZE) {
		_flush();
	}
}

void YAMLWriter::_flush() {
	if (file.is_valid() && buffer.size() > 0) {
		file->store_buffer(buffer.ptr(), buffer.size());
		written += buffer.size();
		buffer.clear();
	}
}

bool YAMLWriter::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
	}
	_abort();
	return false;
}

void YAMLWriter::_abort() {
	file.unref();
	if (opened && !text_mode && !temp_path.is_empty()) {
		Ref<DirAccess> dir = DirAccess::create_for_path(temp_path);
		if (dir.is_valid() && dir->file_exists(temp_path)) {
			dir->remove(temp_path);
		}
	}
	opened = false;
}

// Reads the old file of a named write and writes the part before the entry; the part after it waits for close().
bool YAMLWriter::_read_old_file() {
	if (!FileAccess::exists(path)) {
		return true;
	}
	Error read_error = OK;
	const String old_text = FileAccess::get_file_as_string(path, &read_error);
	if (read_error != OK) {
		return _fail(ERR_INVALID_DATA, vformat("Cannot read \"%s\", it is left as it is.", path));
	}
	return _split_old_file(old_text);
}

bool YAMLWriter::_split_old_file(const String &p_old_text) {
	String text = p_old_text.replace("\r\n", "\n").replace("\r", "\n");
	if (!text.is_empty() && text[0] == 0xFEFF) {
		text = text.substr(1);
	}
	const String refusal = vformat("\"%s\" is left as it is: ", path);
	YAMLText::ParseResult parsed;
	YAMLText::parse(text, parsed);
	if (parsed.error != OK) {
		return _fail(ERR_INVALID_DATA, refusal + vformat("it is no valid YAML (line %d): %s", parsed.line, parsed.message));
	}
	if (parsed.documents.size() > 1) {
		return _fail(ERR_INVALID_DATA, refusal + "it has more than one document.");
	}
	Vector<String> lines = text.split("\n", true);
	if (!lines.is_empty() && lines[lines.size() - 1].is_empty()) {
		lines.remove_at(lines.size() - 1);
	}
	const Variant top = parsed.documents[0];
	if (top.get_type() == Variant::NIL) {
		// No content: comments only, or empty. They stay in front of the new entry.
		for (const String &line : lines) {
			_put(line + "\n");
		}
		return true;
	}
	if (top.get_type() != Variant::DICTIONARY) {
		return _fail(ERR_INVALID_DATA, refusal + "its top is no mapping.");
	}
	for (const String &line : lines) {
		const String stripped = line.strip_edges();
		if (stripped.is_empty() || stripped[0] == '#' || stripped == "---" || stripped[0] == '%') {
			continue;
		}
		if (stripped[0] == '{') {
			return _fail(ERR_INVALID_DATA, refusal + "its top mapping is written in inline style.");
		}
		break;
	}
	// The entries of the top mapping: the first line of each, and where its own lines end.
	Vector<int> starts;
	Vector<String> keys;
	for (int i = 0; i < lines.size(); i++) {
		String key;
		if (_top_key(lines[i], key)) {
			starts.push_back(i);
			keys.push_back(key);
		}
	}
	int found = -1;
	for (int i = 0; i < keys.size(); i++) {
		if (keys[i] == entry_name) {
			found = i;
			break;
		}
	}
	// Comment and empty lines directly above an entry belong to it; the entry before ends at its last other line.
	const auto entry_begin = [&](int p_entry) {
		int begin = starts[p_entry];
		const int limit = p_entry > 0 ? starts[p_entry - 1] + 1 : 0;
		while (begin - 1 >= limit) {
			const String &above = lines[begin - 1];
			if (!above.is_empty() && above[0] == '#') {
				begin--;
			} else {
				break;
			}
		}
		return begin;
	};
	if (found < 0) {
		for (const String &line : lines) {
			_put(line + "\n");
		}
		return true;
	}
	const int begin = starts[found];
	const int end = found + 1 < starts.size() ? entry_begin(found + 1) : int(lines.size());
	if (_has_anchor(lines, begin, end)) {
		return _fail(ERR_INVALID_DATA, refusal + vformat("the entry \"%s\" holds an anchor.", entry_name));
	}
	for (int i = 0; i < begin; i++) {
		_put(lines[i] + "\n");
	}
	// The comment lines directly above the entry are in front of `begin` and are copied with the lines before it.
	for (int i = end; i < lines.size(); i++) {
		suffix += lines[i] + "\n";
	}
	return true;
}

Error YAMLWriter::_open(const String &p_path, const Ref<YAMLOptions> &p_options, bool p_text) {
	options = YAMLOptions::resolve(p_options);
	emit_options = options->get_emit_options();
	path = p_path;
	text_mode = p_text;
	entry_name = options->get_entry_name();
	if (!entry_name.is_empty()) {
		entry_key = YAMLText::key_text(entry_name, emit_options);
	}
	opened = true;
	if (p_text) {
		return OK;
	}
	if (!entry_name.is_empty() && !_read_old_file()) {
		return error;
	}
	temp_path = p_path + ".tmp";
	Error open_error = OK;
	// The part of an old file that stays in front of the entry is in the buffer already; it is flushed with the first block.
	file = FileAccess::open(temp_path, FileAccess::WRITE, &open_error);
	if (file.is_null()) {
		_fail(open_error == OK ? ERR_CANT_OPEN : open_error, vformat("Cannot open \"%s\" for writing.", temp_path));
		return error;
	}
	return OK;
}

Ref<YAMLWriter> YAMLWriter::open(const String &p_path, const Ref<YAMLOptions> &p_options) {
	Ref<YAMLWriter> writer;
	writer.instantiate();
	if (DataRequests::is_writing(p_path)) {
		writer->error = ERR_BUSY;
		writer->error_message = vformat("\"%s\" is being saved in the background.", p_path);
		return writer;
	}
	writer->_open(p_path, p_options, false);
	return writer;
}

Ref<YAMLWriter> YAMLWriter::open_for_request(const String &p_path, const Ref<YAMLOptions> &p_options) {
	Ref<YAMLWriter> writer;
	writer.instantiate();
	writer->_open(p_path, p_options, false);
	return writer;
}

Ref<YAMLWriter> YAMLWriter::open_text(const Ref<YAMLOptions> &p_options) {
	Ref<YAMLWriter> writer;
	writer.instantiate();
	writer->_open(String(), p_options, true);
	return writer;
}

void YAMLWriter::_begin_entry() {
	if (!entry_name.is_empty()) {
		_put(entry_key + ":");
	}
}

Error YAMLWriter::write_record(const Variant &p_record) {
	ERR_FAIL_COND_V_MSG(!opened && error == OK, ERR_UNCONFIGURED, "The YAMLWriter is closed.");
	if (error != OK) {
		return error;
	}
	if (state == STATE_DOCUMENT) {
		_fail(ERR_INVALID_PARAMETER, "A document was written already, no records can follow.");
		return error;
	}
	if (state == STATE_EMPTY) {
		_begin_entry();
		if (!entry_name.is_empty()) {
			_put("\n");
		}
		state = STATE_LIST;
	}
	String text;
	String message;
	const int column = entry_name.is_empty() ? 0 : emit_options.indent_width;
	if (YAMLText::emit_items(Array{ p_record }, emit_options, column, text, message) != OK) {
		_fail(ERR_INVALID_DATA, message);
		return error;
	}
	count++;
	_put(text);
	return OK;
}

Error YAMLWriter::write_records(const Array &p_records) {
	for (int i = 0; i < p_records.size(); i++) {
		const Error err = write_record(p_records[i]);
		if (err != OK) {
			return err;
		}
	}
	return error;
}

Error YAMLWriter::write_document(const Variant &p_value) {
	ERR_FAIL_COND_V_MSG(!opened && error == OK, ERR_UNCONFIGURED, "The YAMLWriter is closed.");
	if (error != OK) {
		return error;
	}
	if (state != STATE_EMPTY) {
		_fail(ERR_INVALID_PARAMETER, "A value was written already.");
		return error;
	}
	state = STATE_DOCUMENT;
	String text;
	String message;
	if (YAMLText::emit_document(p_value, emit_options, text, message) != OK) {
		_fail(ERR_INVALID_DATA, message);
		return error;
	}
	if (entry_name.is_empty()) {
		_put(text);
		return OK;
	}
	_begin_entry();
	const bool block = (p_value.get_type() == Variant::DICTIONARY || p_value.get_type() == Variant::ARRAY) && text != "[]\n" && text != "{}\n";
	if (!block) {
		_put(" " + text);
		return OK;
	}
	_put("\n");
	const String pad = String(" ").repeat(emit_options.indent_width);
	const Vector<String> lines = text.split("\n", false);
	for (const String &line : lines) {
		_put(pad + line + "\n");
	}
	return OK;
}

Error YAMLWriter::_finish() {
	if (state == STATE_EMPTY) {
		_begin_entry();
		_put(entry_name.is_empty() ? "[]\n" : " []\n");
	}
	if (!suffix.is_empty()) {
		_put(suffix);
	}
	return OK;
}

Error YAMLWriter::close_temp() {
	if (error != OK) {
		return error;
	}
	if (!opened) {
		return OK;
	}
	_finish();
	if (text_mode) {
		opened = false;
		return OK;
	}
	_flush();
	if (FileAccess::close_temp(file, temp_path, written) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", temp_path));
		return error;
	}
	opened = false;
	return OK;
}

Error YAMLWriter::close() {
	if (!opened || close_temp() != OK || text_mode) {
		return error;
	}
	if (FileAccess::replace_with_temp(temp_path, path) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot rename \"%s\" to \"%s\".", temp_path, path));
	}
	return error;
}

String YAMLWriter::get_text() const {
	return String::utf8((const char *)buffer.ptr(), buffer.size());
}

YAMLWriter::~YAMLWriter() {
	if (opened) {
		_abort();
	}
}

void YAMLWriter::_bind_methods() {
	ClassDB::bind_static_method("YAMLWriter", D_METHOD("open", "path", "options"), &YAMLWriter::open, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_method(D_METHOD("write_record", "record"), &YAMLWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &YAMLWriter::write_records);
	ClassDB::bind_method(D_METHOD("close"), &YAMLWriter::close);
}
