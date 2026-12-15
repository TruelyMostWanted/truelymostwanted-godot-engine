/**************************************************************************/
/*  text_file.h                                                           */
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

#include "core/io/resource.h"

// A text file as a Resource: the text, the file it came from, load and save, and the error of the last read with
// line and column (0 = unknown). Godot's TextFile API (has_text, get_text, set_text, load_text, reload_from_file) is
// unchanged. Base of the data files (CSV, INI, TOML, XML, YAML), which keep the text of
// the last parse here (#612).
class TextFile : public Resource {
	GDCLASS(TextFile, Resource);

private:
	String path;
	// The files this resource tried to read and could not, with their full path. save() never overwrites them: the text is not theirs.
	PackedStringArray unread_paths;
	bool has_bom = false; // The file starts with a UTF-8 byte order mark. The text does not show it, save() writes it again.

	int _find_unread_path(const String &p_path) const;
	Error _read_text(const String &p_path);

protected:
	String text;
	String error_message;
	int error_line = 0;
	int error_column = 0;

	static void _bind_methods();

	// A `.cfg` file open in a dock follows an edit outside the editor; the Script editor asks before it reloads other text files.
	virtual bool editor_can_reload_from_file() override { return get_path().has_extension("cfg"); }
	void _clear_error();
	// Runs after the text changed (set_text(), load_text(), load(), reload_from_file()), with the error of the old text cleared.
	// A class that parses its text does it here: it sets the error and returns it. Not bound.
	virtual Error _text_changed() { return OK; }

public:
	virtual bool has_text() const;
	virtual String get_text() const;
	virtual void set_text(const String &p_code);
	virtual void reload_from_file() override;
	// Also takes over what is no property: the text of a plain TextFile, the error, the byte order mark and the files that could not be read.
	virtual Error copy_from(const Ref<Resource> &p_resource) override;

	void set_file_path(const String &p_path) { path = p_path; }
	String get_file_path() const { return path; }
	// True when the bytes are UTF-8 text. Prints nothing.
	static bool is_utf8(const uint8_t *p_bytes, int64_t p_size);
	// A file that cannot be read (missing, no UTF-8) sets the error message and leaves the text as it was.
	Error load_text(const String &p_path);

	// Reads the file into the text (like ConfigFile.load(); no resource cache, resource_path unchanged). The data
	// files parse it.
	virtual Error load(const String &p_path);
	// Writes the text to a file. A file that load() could not read is not
	// overwritten until it was read.
	virtual Error save(const String &p_path);
	// Why save() refuses `p_path`, empty when it does not. Not bound.
	String get_save_refusal(const String &p_path) const;

	// The error of the last read or parse: empty message when there was none; the line is 1-based, 0 = unknown.
	String get_error_message() const { return error_message; }
	int get_error_line() const { return error_line; }
	int get_error_column() const { return error_column; }

	// The warning of the resource loaders and savers when a text file is stored inside a resource or scene file
	// (`p_file`) instead of in its own file. Not bound.
	static void warn_embedded(const String &p_file, const String &p_type, bool p_saving);
};
