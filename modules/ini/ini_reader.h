/**************************************************************************/
/*  ini_reader.h                                                          */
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

#pragma once

#include "ini_options.h"

#include "core/io/data_result.h"
#include "core/io/ini_text.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_set.h"

// Reads an INI file record by record (#847): one 64 KiB chunk and one record in memory. A record is a top section with its
// sub-sections (`[0]`, `[0/reward]`, `[0/objectives/0]`), or the top keys of a file without sections. Values are text.
class INIReader : public RefCounted {
	GDCLASS(INIReader, RefCounted);

	Ref<INIOptions> options;
	INIText::LineSource source;
	LocalVector<String> name_path;
	bool opened = false;
	bool eof = false;
	Error error = OK;
	String error_message;
	int error_line = 0;
	PackedStringArray warnings;

	// The header of the next record, read while the previous one ended.
	bool has_pending = false;
	String pending_label;
	// Entries of a section that is not read are skipped.
	bool skip_entries = false;
	bool seen_section = false;
	HashSet<String> labels;
	Dictionary top_keys;
	bool has_top_keys = false;
	bool top_warned = false;
	bool single = false;
	int record_count = 0;
	String last_label;

	// A key read before: the bytes decide equality, the String is shared by every entry of that key.
	struct KeyEntry {
		String key;
		LocalVector<uint8_t> bytes;
	};
	static constexpr uint32_t KEY_CACHE_SIZE = 64;
	// What the fast path made of a line that holds only ASCII.
	enum FastKind {
		FAST_NONE, // Anything else: the general path reads the line.
		FAST_SKIP,
		FAST_SECTION, // A section label without `/` and quotes.
		FAST_ENTRY, // `key=value` with a key without `.` and quotes.
	};
	struct FastLine {
		const uint8_t *key = nullptr;
		int64_t key_length = 0;
		const uint8_t *value = nullptr;
		int64_t value_length = 0;
	};

	LocalVector<KeyEntry *> key_cache;
	uint32_t key_hint = 0;

	static FastKind _classify_fast(const uint8_t *p_line, int64_t p_length, FastLine &r_fast);
	static String _ascii_string(const uint8_t *p_bytes, int64_t p_length);
	const String &_key_string(const uint8_t *p_bytes, int64_t p_length, String &r_scratch);
	void _clear_keys();

	void _fail(Error p_error, const String &p_message, int p_line);
	void _warn(int p_line, const String &p_message);
	void _start(const Ref<INIOptions> &p_options);
	bool _next_record(Dictionary &r_record);

protected:
	static void _bind_methods();

public:
	static Ref<INIReader> open(const String &p_path, const Ref<INIOptions> &p_options = Ref<INIOptions>());

	// C++: reads a text instead of a file (text calls, checks).
	static Ref<INIReader> open_text(const String &p_text, const Ref<INIOptions> &p_options = Ref<INIOptions>());

	bool is_open() const { return opened; }
	Variant read_record();
	Array read_records(int p_count);
	bool is_eof() const { return eof && !has_pending; }
	int get_line() const { return source.get_line(); }
	Ref<DataResult> get_result() const;
	void close();

	// C++: the record with the label of its section (empty for the top keys), for typed `Dictionary` targets.
	bool read_entry(String &r_key, Variant &r_value);
	// The file had no section: its one record is the top keys.
	bool is_single() const { return single; }

	~INIReader();
};
