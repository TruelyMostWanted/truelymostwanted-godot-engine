/**************************************************************************/
/*  editor_data_format.h                                                  */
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

#include "core/io/data_result.h"
#include "core/io/resource.h"
#include "core/object/ref_counted.h"
#include "core/object/script_language.h"

// What a data file module registers in the editor (#830): its name and file endings, whether it nests, and how to write a file,
// read a file, list its tables, give its tree and change one value in its text. Docks and menus use only this class
// (through EditorDataFormats), never a concrete format. Editor plugins in GDScript, C# and GDExtension override the virtual methods.
// `options` is the options object of the format (for example a JSONOptions), or null for the Project Settings.
class EditorDataFormat : public RefCounted {
	GDCLASS(EditorDataFormat, RefCounted);

protected:
	static void _bind_methods();

	GDVIRTUAL0RC(String, _get_format_name)
	GDVIRTUAL0RC(PackedStringArray, _get_file_endings)
	GDVIRTUAL0RC(bool, _nests)
	GDVIRTUAL4RC(Ref<DataResult>, _write_file, String, Variant, Ref<Resource>, Ref<Resource>)
	GDVIRTUAL3RC(Ref<DataResult>, _read_file, String, Ref<Resource>, Ref<Resource>)
	GDVIRTUAL3RC(PackedStringArray, _list_tables, String, Ref<Resource>, Ref<Resource>)
	GDVIRTUAL3RC(Variant, _get_tree, String, Ref<Resource>, Ref<Resource>)
	GDVIRTUAL0RC(StringName, _get_layout_class)
	GDVIRTUAL4RC(Ref<DataResult>, _set_value, String, String, Variant, Ref<Resource>)
	GDVIRTUAL0RC(Ref<Resource>, _create_options)

public:
	// The name shown in menus (`JSON`); unique in the registry.
	virtual String get_format_name() const;
	// The file endings without the dot, lower case (`json`, `yml`).
	virtual PackedStringArray get_file_endings() const;
	// Whether the format holds nested values (JSON, YAML, TOML, XML) or only flat tables (CSV, INI, SQLite).
	virtual bool nests() const;
	// Whether the ending of `p_path` is one of the file endings.
	bool handles_file(const String &p_path) const;

	// The values are plain values (DataMapper.to_values()). Result without a virtual: ERR_UNAVAILABLE.
	Ref<DataResult> write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const;
	// The value of the result is the plain values of the file.
	Ref<DataResult> read_file(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const;
	virtual PackedStringArray list_tables(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const;
	// The tree of the file as nested Dictionary and Array; null if the format gives none.
	Variant get_tree(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const;
	// The class of the `layout` argument of the calls above (`BinaryLayout`); empty: the format takes none. Text formats keep their
	// DataLayout in `options.layout` and ignore the argument.
	virtual StringName get_layout_class() const;
	// A NEW options object per call, filled like the format's create_from_project_settings(). Null: the format has no options
	// (a dialog hides its settings and passes null).
	Ref<Resource> create_options() const;
	// Changes the value at `p_variable` (`objectives[2].reward.gold`) in `p_text`; the value of the result is the new text.
	Ref<DataResult> set_value(const String &p_text, const String &p_variable, const Variant &p_value, const Ref<Resource> &p_options = Ref<Resource>()) const;
};
