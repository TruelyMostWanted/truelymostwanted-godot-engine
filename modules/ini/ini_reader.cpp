/**************************************************************************/
/*  ini_reader.cpp                                                        */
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

#include "ini_reader.h"

#include "core/object/class_db.h"

void INIReader::_fail(Error p_error, const String &p_message, int p_line) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
		error_line = p_line;
	}
	eof = true;
	has_pending = false;
}

void INIReader::_warn(int p_line, const String &p_message) {
	warnings.push_back(vformat("Line %d: %s", p_line, p_message));
}

void INIReader::_start(const Ref<INIOptions> &p_options) {
	options = INIOptions::resolve(p_options);
	const String name = options->get_entry_name();
	if (!name.is_empty()) {
		LocalVector<INIText::Segment> segments;
		String message;
		if (!INIText::split_path(name, '/', segments, message)) {
			_fail(ERR_INVALID_PARAMETER, vformat("The name \"%s\" is not valid: %s", name, message), 0);
			return;
		}
		for (const INIText::Segment &segment : segments) {
			name_path.push_back(segment.text);
		}
	}
	opened = true;
}

Ref<INIReader> INIReader::open(const String &p_path, const Ref<INIOptions> &p_options) {
	Ref<INIReader> reader;
	reader.instantiate();
	reader->_start(p_options);
	if (reader->error != OK) {
		return reader;
	}
	const Error err = reader->source.open_file(p_path);
	if (err != OK) {
		reader->opened = false;
		reader->_fail(err, vformat("Cannot open \"%s\": %s", p_path, error_names[err]), 0);
	}
	return reader;
}

Ref<INIReader> INIReader::open_text(const String &p_text, const Ref<INIOptions> &p_options) {
	Ref<INIReader> reader;
	reader.instantiate();
	reader->_start(p_options);
	if (reader->error == OK) {
		reader->source.open_text(p_text);
	}
	return reader;
}

// Looks at a line in bytes. Only a line of ASCII without NUL is judged here, so the String the general path would make has the
// same length and text; everything the general path must see (quotes in a key, paths, errors) is FAST_NONE.
INIReader::FastKind INIReader::_classify_fast(const uint8_t *p_line, int64_t p_length, FastLine &r_fast) {
	bool plain = true;
	int64_t first = -1;
	int64_t last = -1;
	int64_t equal = -1;
	int64_t quote = -1;
	for (int64_t i = 0; i < p_length; i++) {
		const uint8_t c = p_line[i];
		plain &= uint8_t(c - 1) < 0x7F;
		if (c > 32) {
			if (first < 0) {
				first = i;
			}
			last = i;
			if (equal < 0) {
				if (c == '=') {
					equal = i;
				} else if (c == '"' && quote < 0) {
					quote = i;
				}
			}
		}
	}
	if (!plain) {
		return FAST_NONE;
	}
	if (first < 0 || p_line[first] == ';' || p_line[first] == '#') {
		return FAST_SKIP;
	}
	if (p_line[first] == '[') {
		if (p_line[last] != ']' || last == first) {
			return FAST_NONE;
		}
		int64_t begin = first + 1;
		int64_t end = last;
		while (begin < end && p_line[begin] <= 32) {
			begin++;
		}
		while (end > begin && p_line[end - 1] <= 32) {
			end--;
		}
		if (begin == end) {
			return FAST_NONE;
		}
		for (int64_t i = begin; i < end; i++) {
			if (p_line[i] == '/' || p_line[i] == '"') {
				return FAST_NONE;
			}
		}
		r_fast.key = p_line + begin;
		r_fast.key_length = end - begin;
		return FAST_SECTION;
	}
	// `equal` is the first `=`; a quote before it is a quoted name.
	if (equal <= first || (quote >= 0 && quote < equal)) {
		return FAST_NONE;
	}
	int64_t key_end = equal;
	while (key_end > first && p_line[key_end - 1] <= 32) {
		key_end--;
	}
	for (int64_t i = first; i < key_end; i++) {
		if (p_line[i] == '.') {
			return FAST_NONE;
		}
	}
	int64_t value_begin = equal + 1;
	while (value_begin <= last && p_line[value_begin] <= 32) {
		value_begin++;
	}
	int64_t value_end = last + 1;
	if (value_begin >= value_end) {
		value_begin = value_end = equal + 1;
	} else if (p_line[value_begin] == '"' && value_end - value_begin >= 2) {
		// A quoted value without escapes and inner quotes is its inside; anything else is decoded by the general path.
		if (p_line[value_end - 1] != '"') {
			// Not one quoted string: the text stays as it is, unless it holds an opening quote that closes (then it is decoded).
			for (int64_t i = value_begin + 1; i < value_end; i++) {
				if (p_line[i] == '"' || p_line[i] == '\\') {
					return FAST_NONE;
				}
			}
		} else {
			for (int64_t i = value_begin + 1; i < value_end - 1; i++) {
				if (p_line[i] == '"' || p_line[i] == '\\') {
					return FAST_NONE;
				}
			}
			value_begin++;
			value_end--;
		}
	}
	r_fast.key = p_line + first;
	r_fast.key_length = key_end - first;
	r_fast.value = p_line + value_begin;
	r_fast.value_length = value_end - value_begin;
	return FAST_ENTRY;
}

String INIReader::_ascii_string(const uint8_t *p_bytes, int64_t p_length) {
	String text;
	if (p_length > 0) {
		text.resize_uninitialized(p_length + 1);
		char32_t *out = text.ptrw();
		for (int64_t i = 0; i < p_length; i++) {
			out[i] = p_bytes[i];
		}
		out[p_length] = 0;
	}
	return text;
}

// The String of a key; the keys of the first records are kept and found again by their bytes, in the order they came.
const String &INIReader::_key_string(const uint8_t *p_bytes, int64_t p_length, String &r_scratch) {
	const uint32_t count = key_cache.size();
	for (uint32_t n = 0; n < count; n++) {
		uint32_t at = key_hint + n;
		if (at >= count) {
			at -= count;
		}
		const KeyEntry *entry = key_cache[at];
		if (entry->bytes.size() == p_length && memcmp(entry->bytes.ptr(), p_bytes, p_length) == 0) {
			key_hint = at + 1;
			return entry->key;
		}
	}
	r_scratch = _ascii_string(p_bytes, p_length);
	if (count < KEY_CACHE_SIZE && p_length <= 64) {
		KeyEntry *entry = memnew(KeyEntry);
		entry->key = r_scratch;
		entry->bytes.resize(p_length);
		memcpy(entry->bytes.ptr(), p_bytes, p_length);
		key_cache.push_back(entry);
		return entry->key;
	}
	return r_scratch;
}

void INIReader::_clear_keys() {
	for (KeyEntry *entry : key_cache) {
		memdelete(entry);
	}
	key_cache.clear();
	key_hint = 0;
}

bool INIReader::_next_record(Dictionary &r_record) {
	if (!opened || (eof && !has_pending) || error != OK) {
		return false;
	}
	const bool named = !name_path.is_empty();
	bool in_record = false;
	String label;
	LocalVector<INIText::Segment> sub;
	Dictionary record;
	int64_t size = 0;
	if (has_pending) {
		has_pending = false;
		in_record = true;
		label = pending_label;
	}
	String line;
	while (true) {
		bool too_long = false;
		const uint8_t *view = nullptr;
		int64_t view_length = 0;
		if (!source.read_line_view(view, view_length, INIText::MAX_RECORD_SIZE, too_long)) {
			if (too_long) {
				_fail(ERR_OUT_OF_MEMORY, "A line is longer than 16 MiB.", source.get_line() + 1);
				return false;
			}
			break;
		}
		const int number = source.get_line();
		FastLine fast;
		const FastKind fast_kind = _classify_fast(view, view_length, fast);
		if (fast_kind != FAST_NONE) {
			// An ASCII line has as many characters as bytes.
			size += view_length + 1;
		} else {
			line = String::utf8((const char *)view, view_length);
			size += line.length() + 1;
		}
		if (size > INIText::MAX_RECORD_SIZE) {
			_fail(ERR_OUT_OF_MEMORY, "A record is larger than 16 MiB.", number);
			return false;
		}
		if (fast_kind == FAST_SKIP) {
			continue;
		}
		if (fast_kind == FAST_ENTRY && sub.is_empty()) {
			if (skip_entries) {
				continue;
			}
			Dictionary *target = nullptr;
			if (in_record) {
				target = &record;
			} else if (!named && !seen_section) {
				target = &top_keys;
			} else {
				continue;
			}
			String scratch;
			const String &key = _key_string(fast.key, fast.key_length, scratch);
			const int before = target->size();
			Variant &slot = (*target)[key];
			if (target->size() > before) {
				slot = _ascii_string(fast.value, fast.value_length);
			} else if (slot.get_type() == Variant::STRING) {
				slot = _ascii_string(fast.value, fast.value_length);
				_warn(number, vformat("The key \"%s\" is there twice, the last one counts.", key));
			} else {
				// The key holds a section: the general path gives the error.
				LocalVector<INIText::Segment> full;
				INIText::Segment segment;
				segment.text = key;
				full.push_back(segment);
				bool replaced = false;
				String message;
				if (!INIText::place_value(*target, full, _ascii_string(fast.value, fast.value_length), false, replaced, message)) {
					_fail(ERR_INVALID_DATA, message, number);
					return false;
				}
			}
			if (!in_record) {
				has_top_keys = true;
			}
			continue;
		}
		String head;
		String value;
		String message;
		INIText::LineKind kind;
		if (fast_kind == FAST_SECTION && !named) {
			// A label alone is the whole path: no `/` to split.
			head = _ascii_string(fast.key, fast.key_length);
			kind = INIText::LINE_SECTION;
		} else {
			if (fast_kind != FAST_NONE) {
				line = String::utf8((const char *)view, view_length);
			}
			kind = INIText::classify(line, head, value, message);
		}
		if (kind == INIText::LINE_SKIP) {
			continue;
		}
		if (kind == INIText::LINE_ERROR) {
			_fail(ERR_PARSE_ERROR, message, number);
			return false;
		}
		if (kind == INIText::LINE_SECTION) {
			LocalVector<INIText::Segment> path;
			if (fast_kind == FAST_SECTION && !named) {
				INIText::Segment segment;
				segment.text = head;
				path.push_back(segment);
			} else if (!INIText::split_path(head, '/', path, message)) {
				_fail(ERR_PARSE_ERROR, vformat("The section [%s] is not valid: %s", head, message), number);
				return false;
			}
			seen_section = true;
			uint32_t first = 0;
			bool foreign = false;
			if (named) {
				if (path.size() <= name_path.size()) {
					foreign = true;
				}
				for (uint32_t i = 0; !foreign && i < name_path.size(); i++) {
					foreign = path[i].text != name_path[i];
				}
				first = name_path.size();
			}
			if (foreign) {
				skip_entries = true;
				if (in_record) {
					r_record = record;
					record_count++;
					last_label = label;
					return true;
				}
				continue;
			}
			skip_entries = false;
			const String section_label = path[first].text;
			LocalVector<INIText::Segment> section_sub;
			for (uint32_t i = first + 1; i < path.size(); i++) {
				section_sub.push_back(path[i]);
			}
			if (section_sub.is_empty()) {
				if (labels.has(section_label)) {
					_fail(ERR_INVALID_DATA, vformat("The section [%s] is there twice.", head), number);
					return false;
				}
				labels.insert(section_label);
				if (has_top_keys && !top_warned) {
					top_warned = true;
					_warn(number, "The keys before the first section are not read in a file with sections.");
				}
				if (in_record) {
					has_pending = true;
					pending_label = section_label;
					r_record = record;
					record_count++;
					last_label = label;
					return true;
				}
				in_record = true;
				label = section_label;
				sub.clear();
				continue;
			}
			if (!in_record || section_label != label) {
				_fail(ERR_PARSE_ERROR, vformat("The section [%s] must follow its record [%s] before the next record.", head, section_label), number);
				return false;
			}
			sub.clear();
			for (const INIText::Segment &segment : section_sub) {
				sub.push_back(segment);
			}
			bool replaced = false;
			if (!INIText::place_value(record, sub, Variant(), true, replaced, message)) {
				_fail(ERR_INVALID_DATA, message, number);
				return false;
			}
			continue;
		}
		// An entry.
		if (skip_entries) {
			continue;
		}
		LocalVector<INIText::Segment> key;
		if (!INIText::split_path(head, '.', key, message)) {
			_fail(ERR_PARSE_ERROR, vformat("The key \"%s\" is not valid: %s", head, message), number);
			return false;
		}
		LocalVector<INIText::Segment> full;
		for (const INIText::Segment &segment : sub) {
			full.push_back(segment);
		}
		for (const INIText::Segment &segment : key) {
			full.push_back(segment);
		}
		bool replaced = false;
		const String text = INIText::decode_value(value);
		if (in_record) {
			if (!INIText::place_value(record, full, text, false, replaced, message)) {
				_fail(ERR_INVALID_DATA, message, number);
				return false;
			}
		} else if (!named && !seen_section) {
			if (!INIText::place_value(top_keys, full, text, false, replaced, message)) {
				_fail(ERR_INVALID_DATA, message, number);
				return false;
			}
			has_top_keys = true;
		} else {
			continue;
		}
		if (replaced) {
			_warn(number, vformat("The key \"%s\" is there twice, the last one counts.", head));
		}
	}
	eof = true;
	if (in_record) {
		r_record = record;
		record_count++;
		last_label = label;
		return true;
	}
	if (!named && has_top_keys && record_count == 0 && labels.is_empty()) {
		r_record = top_keys;
		single = true;
		record_count++;
		last_label = String();
		return true;
	}
	if (named && record_count == 0) {
		_fail(ERR_DOES_NOT_EXIST, vformat("The file has no sections of \"%s\".", options->get_entry_name()), source.get_line());
	}
	return false;
}

Variant INIReader::read_record() {
	Dictionary record;
	if (!_next_record(record)) {
		return Variant();
	}
	return record;
}

Array INIReader::read_records(int p_count) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		Dictionary record;
		if (!_next_record(record)) {
			break;
		}
		records.push_back(record);
	}
	return records;
}

bool INIReader::read_entry(String &r_key, Variant &r_value) {
	Dictionary record;
	if (!_next_record(record)) {
		return false;
	}
	r_key = last_label;
	r_value = record;
	return true;
}

Ref<DataResult> INIReader::get_result() const {
	return DataResult::create(Variant(), error, error_message, error_line, 0, String(), warnings);
}

void INIReader::close() {
	source.close();
	opened = false;
	eof = true;
	has_pending = false;
	labels.clear();
	_clear_keys();
}

void INIReader::_bind_methods() {
	ClassDB::bind_static_method("INIReader", D_METHOD("open", "path", "options"), &INIReader::open, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &INIReader::is_open);
	ClassDB::bind_method(D_METHOD("read_record"), &INIReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &INIReader::read_records);
	ClassDB::bind_method(D_METHOD("is_eof"), &INIReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_line"), &INIReader::get_line);
	ClassDB::bind_method(D_METHOD("get_result"), &INIReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &INIReader::close);
}

INIReader::~INIReader() {
	close();
}
