/**************************************************************************/
/*  binary_record_file.h                                                  */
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

#include "../binary_layout.h"

#include "core/io/resource_loader.h"
#include "editor/data/editor_data_table.h"

// A binary layout file (`.bin`) in the editor (#873, T7 of #874): the Tables dock shows its records once a BinaryLayout is
// assigned (#819); without one only its size. Editor only, internal. Loading it reads nothing: the records are read when
// the dock asks for them, with the layout next to the file (`<name>_binary_layout.tres`, what Serialize As writes) or one
// set with set_layout(). Edits change the records in memory; save_records() writes them all through BinaryRecordWriter
// (a temp file, renamed on success), so a refused write never leaves a half file.
class BinaryRecordFile : public Resource {
	GDCLASS(BinaryRecordFile, Resource);

	Ref<BinaryLayout> layout;
	String layout_path;
	Array records;
	Array saved_records;
	bool read = false;
	String read_error;
	uint64_t read_time = 0; // Modified time and size of the file when it was read or saved.
	int64_t read_size = -1;

	void _stamp();

protected:
	static void _bind_methods();

public:
	// The layout file Serialize As writes next to a binary file.
	static String get_default_layout_path(const String &p_path) { return p_path.get_basename() + "_binary_layout.tres"; }

	int64_t get_file_size() const;
	// The layout the records are read with; the records are read again with the next get_records().
	void set_layout(const Ref<BinaryLayout> &p_layout, const String &p_path = String());
	Ref<BinaryLayout> get_layout() const { return layout; }
	String get_layout_path() const { return layout_path; }
	// Reads the records with the layout. Why they cannot be read: no layout (empty message), a size that is no multiple of
	// the record size, a reader error.
	Error read_records();
	bool is_readable();
	String get_read_error() const { return read_error; }
	const Array &get_records();
	// Takes the records when every value fits its field (the writer's rules: range, text bytes, kind); else ERR_INVALID_DATA
	// with the reason, and the records stay as they were.
	Error set_records(const Array &p_records, String &r_message);
	// True when the file on disk changed since its records were read or saved (Serialize As wrote it again).
	bool is_changed_on_disk() const;
	// True while the records differ from the file (undo back to the saved records is unmodified).
	bool is_modified() const { return read && records != saved_records; }
	// Writes the records to the file. Refused (nothing written) without readable records, or when the file changed on disk.
	Error save_records(String &r_message);
	String save_records_bind();
};

class ResourceFormatLoaderBinaryRecordFile : public ResourceFormatLoader {
	GDSOFTCLASS(ResourceFormatLoaderBinaryRecordFile, ResourceFormatLoader);

public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	// A `.bin` file is a binary record file only when its layout file `<name>_binary_layout.tres` lies next to it (#873);
	// every other one (a glTF buffer, an inner file) stays an ordinary file.
	virtual bool recognize_path(const String &p_path, const String &p_for_type = String()) const override;
	virtual bool handles_type(const String &p_type) const override;
	virtual String get_resource_type(const String &p_path) const override;
	// Binary files are data, like JSON files: no `*.uid` file next to them.
	virtual ResourceUID::ID get_resource_uid(const String &p_path) const override { return ResourceUID::INVALID_ID; }
	virtual bool has_custom_uid_support() const override { return true; }
};

// The table source of a BinaryRecordFile (kind `binary`): one column per field of the layout, typed by its kind. A value
// that does not fit its field is refused on write-back with the reason; the table is read again.
class BinaryRecordTable : public EditorDataTable {
	GDCLASS(BinaryRecordTable, EditorDataTable);

protected:
	virtual void _load() override;
	virtual void _commit() override;

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations);
	static Variant::Type get_kind_type(BinaryLayout::FieldKind p_kind);
};
