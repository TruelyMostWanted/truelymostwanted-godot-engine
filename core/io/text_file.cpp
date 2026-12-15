/**************************************************************************/
/*  text_file.cpp                                                         */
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

#include "text_file.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"

bool TextFile::has_text() const {
	return !text.is_empty();
}

String TextFile::get_text() const {
	return text;
}

void TextFile::set_text(const String &p_code) {
	text = p_code;
	_clear_error();
	_text_changed();
}

void TextFile::reload_from_file() {
	load_text(path);
}

void TextFile::warn_embedded(const String &p_file, const String &p_type, bool p_saving) {
	WARN_PRINT(vformat("'%s' %s a %s inside the resource file. Text files belong in their own file: save it as its own file (for example .json or .csv) and reference it by path.", p_file, p_saving ? "saves" : "stores", p_type));
}

Error TextFile::load_text(const String &p_path) {
	// Stays when the file cannot be read; a text that was read clears it.
	_clear_error();
	error_message = vformat("Cannot read \"%s\".", p_path);

	Vector<uint8_t> sourcef;
	Error err;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);

	ERR_FAIL_COND_V_MSG(err, err, "Cannot open TextFile '" + p_path + "'.");

	uint64_t len = f->get_length();
	sourcef.resize(len + 1);
	uint8_t *w = sourcef.ptrw();
	uint64_t r = f->get_buffer(w, len);

	ERR_FAIL_COND_V(r != len, ERR_CANT_OPEN);
	w[len] = 0;

	String s;
	error_message = vformat("\"%s\" is not valid UTF-8.", p_path);
	ERR_FAIL_COND_V_MSG(s.append_utf8((const char *)w) != OK, ERR_INVALID_DATA, "Script '" + p_path + "' contains invalid unicode (UTF-8), so it was not loaded. Please ensure that scripts are saved in valid UTF-8 unicode.");
	text = s;
	path = p_path;
	_clear_error();
#ifdef TOOLS_ENABLED
	if (ResourceLoader::get_timestamp_on_load()) {
		set_last_modified_time(FileAccess::get_modified_time(path));
	}
#endif // TOOLS_ENABLED
	return _text_changed();
}

void TextFile::_clear_error() {
	error_message = String();
	error_line = 0;
	error_column = 0;
}

Error TextFile::load(const String &p_path) {
	return load_text(p_path);
}

Error TextFile::save(const String &p_path) {
	Error err = OK;
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Can't open '%s' for writing (in exported projects, res:// is read-only: use user://).", p_path));
	file->store_string(get_text());
	if (file->get_error() != OK && file->get_error() != ERR_FILE_EOF) {
		return ERR_CANT_CREATE;
	}
	return OK;
}

void TextFile::_bind_methods() {
	ClassDB::bind_method(D_METHOD("has_text"), &TextFile::has_text);
	ClassDB::bind_method(D_METHOD("get_text"), &TextFile::get_text);
	ClassDB::bind_method(D_METHOD("set_text", "text"), &TextFile::set_text);
	ClassDB::bind_method(D_METHOD("load_text", "path"), &TextFile::load_text);
	ClassDB::bind_method(D_METHOD("load", "path"), &TextFile::load);
	ClassDB::bind_method(D_METHOD("save", "path"), &TextFile::save);
	ClassDB::bind_method(D_METHOD("get_error_message"), &TextFile::get_error_message);
	ClassDB::bind_method(D_METHOD("get_error_line"), &TextFile::get_error_line);
	ClassDB::bind_method(D_METHOD("get_error_column"), &TextFile::get_error_column);
}
