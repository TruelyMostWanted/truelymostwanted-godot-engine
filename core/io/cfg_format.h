/**************************************************************************/
/*  cfg_format.h                                                          */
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

#include "core/io/text_data_file.h"
#include "core/variant/dictionary.h"

// A CFG file as a Resource: one flat `Dictionary` of String keys to Variant values, one `key=value` line per entry,
// values in Godot Variant syntax like ConfigFile. No sections: a `[section]` line is a parse error (use INI or
// ConfigFile). Saves only as `.cfg`. Shares the line scanner with INI (KeyValueScanner).
class CFG : public TextDataFile {
	GDCLASS(CFG, TextDataFile);

protected:
	static void _bind_methods();

	virtual Error _parse_data(const String &p_text, const Ref<SerializerOptions> &p_options, Variant &r_data, String &r_error, int &r_line, int &r_column) override;
	virtual Error _encode_data(const Variant &p_data, const Ref<SerializerOptions> &p_options, String &r_text, String &r_error) const override;
	virtual Variant _get_empty_data() const override { return Dictionary(); }
	virtual Variant::Type _get_data_type() const override { return Variant::DICTIONARY; }
	virtual void _get_extensions(List<String> *r_extensions) const override;

public:
	// ConfigFile API without the section argument.
	void set_value(const String &p_key, const Variant &p_value);
	Variant get_value(const String &p_key, const Variant &p_default = Variant()) const;
	bool has_key(const String &p_key) const;
	PackedStringArray get_keys() const;
	void erase_key(const String &p_key);

	CFG();
};
