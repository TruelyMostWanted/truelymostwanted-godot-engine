/**************************************************************************/
/*  text_data_file.h                                                      */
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

#include "core/io/data_table_validation.h"
#include "core/io/serializer_options.h"
#include "core/io/text_file.h"
#include "core/templates/list.h"
#include "core/variant/variant.h"

class DataTableSchema;

// Base of the data file classes JSON, CSV, INI, CFG, XML, TOML and YAML (and of formats added by modules or extensions). A TextFile
// (the text, load, save, error with line/column) with parsed `data` on top.
// One instance holds the parsed `data` of one text file. Like JSON, the classes are Resources: load() of a
// plain file returns them, and the static parse_string()/stringify() of every format stay available.
// The text given to parse() can be kept (the editor does), so saving an unchanged file keeps comments and
// formatting; any change of `data` drops the kept text. The text options of a format (CSV.delimiter, XML.indent, ...) are
// properties of the format class.
// Responsibility (#421, #434): the text document only — parse with kept text, errors with line/column, options,
// load/save, validate, extensions. No data model shared by the formats: each class types `data` and has its own
// editing API and inspector; docks by use (Data Tree for structure, the shared Data Tables dock). New virtuals
// here only for this lifecycle (truely/ARCHITECTURE.md 2.7).
class TextDataFile : public TextFile {
	GDCLASS(TextDataFile, TextFile);

	Variant format_data;

protected:
	static void _bind_methods();

	// Format hooks. `p_options` maps objects only; its `format` is this resource, so the text options of the format
	// (delimiter, indent, ...) are its own properties. On error, set r_error and the 1-based
	// r_line/r_column (0 = unknown).
	virtual Error _parse_data(const String &p_text, const Ref<SerializerOptions> &p_options, Variant &r_data, String &r_error, int &r_line, int &r_column);
	virtual Error _encode_data(const Variant &p_data, const Ref<SerializerOptions> &p_options, String &r_text, String &r_error) const;
	// Value of `data` after clear() or a failed parse().
	virtual Variant _get_empty_data() const { return Variant(); }
	// Type `data` must have (Variant::NIL = any).
	virtual Variant::Type _get_data_type() const { return Variant::NIL; }
	virtual void _get_extensions(List<String> *r_extensions) const {}
	// Sets the properties the extension of `p_path` needs while they are at their default (a tab for `.tsv`).
	virtual void _apply_path_defaults(const String &p_path) {}
	// Called after `data` was replaced (parse(), set_data(), clear()), for caches of subclasses.
	virtual void _data_replaced() {}
	// Called by clear(), for state of subclasses beside `data`.
	virtual void _cleared() {}
	// Data files reload like any Resource after an external edit (a plain TextFile does not).
	virtual bool editor_can_reload_from_file() override { return true; }

	// Validates `data` against a schema (default: DataTableSchema.validate(data)).
	virtual Ref<DataTableValidation> _validate_data(const Ref<DataTableSchema> &p_schema, const Ref<DataTableValidationOptions> &p_options) const;
	// Sets the lines of the issues from the kept text (default: DataTableValidation.resolve_lines()).
	virtual void _resolve_issue_lines(const Ref<DataTableValidation> &p_validation, const String &p_text) const;

	// For subclasses that change `data` in place: drops the kept text and emits `changed`.
	void _mark_data_changed();
	// Options for the hooks: default mapping options whose `format` is this resource.
	// Direct access for subclasses; call _mark_data_changed() after a change.
	Variant &_get_data_ref() { return format_data; }

public:
	void set_data(const Variant &p_data);
	Variant get_data() const { return format_data; }

	// Sets the properties that the extension of `p_path` needs (a tab for `.tsv`) if they are at their default. Called by
	// load(), save() and the resource loader and saver before reading or writing a file.
	void apply_path_defaults(const String &p_path);

	// Parses `p_text` into `data`. With `p_keep_text`, the text is kept for get_parsed_text() (also on error).
	Error parse(const String &p_text, bool p_keep_text = false);
	// `data` as text of this format, using the properties of the format. Prints an error and returns an empty String if `data` does not fit the format.
	String encode_to_text() const;
	// Text for saving: the kept text if `data` was not changed since parse(), otherwise the encoded `data`.
	Error get_save_text(String &r_text, String &r_error) const;
	void clear();

	// Validates `data` against `p_schema`. After a failed parse(), the result is the parse error. With
	// DataTableValidationOptions.keep_positions and the text kept by parse(), issues get their line.
	Ref<DataTableValidation> validate(const Ref<DataTableSchema> &p_schema, const Ref<DataTableValidationOptions> &p_options = Ref<DataTableValidationOptions>()) const;

	// Reads and parses a file (like ConfigFile.load(); no resource cache, resource_path unchanged).
	virtual Error load(const String &p_path) override;
	// Writes the text of get_save_text() to a file (like ConfigFile.save()).
	virtual Error save(const String &p_path) override;

	// TextFile: the text is the kept text of the last parse(); get_text() is the text the file has when saved (the kept
	// text, or `data` encoded); set_text() parses the text and keeps it.
	virtual bool has_text() const override { return !get_text().is_empty(); }
	virtual String get_text() const override;
	virtual void set_text(const String &p_code) override;
	virtual void reload_from_file() override;

	// The text kept by parse() (empty if it was not kept or `data` changed since).
	String get_parsed_text() const { return text; }
	// Keeps `p_text` as the kept text without parsing it; the caller has checked that it reads as `data` (#577). Not bound.
	void set_parsed_text(const String &p_text) { text = p_text; }

	void get_recognized_extensions_list(List<String> *r_extensions) const { _get_extensions(r_extensions); }
	PackedStringArray get_recognized_extensions() const;
	// True if `p_path` has one of the extensions of this format.
	bool is_recognized_path(const String &p_path) const;
};
