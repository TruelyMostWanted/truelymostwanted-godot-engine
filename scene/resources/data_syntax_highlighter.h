/**************************************************************************/
/*  data_syntax_highlighter.h                                             */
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

#include "core/io/data_table.h"
#include "core/object/object_id.h"
#include "core/templates/local_vector.h"
#include "scene/resources/syntax_highlighter.h"

// Runtime syntax highlighters of the data formats (#584). The rules of a format live here (JSON, INI, CSV, XML) or in
// the module of the format (YAML, TOML); the colors come from the owner: DataEdit takes them from its theme, the
// editor highlighters from the editor settings.
class DataSyntaxHighlighter : public SyntaxHighlighter {
	GDCLASS(DataSyntaxHighlighter, SyntaxHighlighter)

public:
	struct Colors {
		Color text = Color(0.8, 0.81, 0.82);
		Color symbol = Color(0.67, 0.79, 1);
		Color number = Color(0.63, 1, 0.88);
		Color string = Color(1, 0.93, 0.63);
		Color comment = Color(0.8, 0.81, 0.82, 0.5);
		Color keyword = Color(1, 0.44, 0.52);
		Color function = Color(0.34, 0.7, 1); // Tags, sections.
		Color member = Color(0.74, 0.88, 1); // Keys, attributes.
		Color base_type = Color(0.26, 1, 0.76);
	};

	typedef Ref<DataSyntaxHighlighter> (*Factory)();

private:
	// Factories of the highlighters that modules provide (YAML, TOML), by DataTable.Format.
	static inline Factory factories[DataTable::FORMAT_MAX] = {};

protected:
	Colors colors;

public:
	void set_colors(const Colors &p_colors) { colors = p_colors; }
	const Colors &get_colors() const { return colors; }
	// The column separator of CSV; other formats ignore it.
	virtual void set_delimiter(char32_t p_delimiter) {}

	// The highlighter of a `DataTable.Format` value (JSON, CSV, INI, XML, YAML, TOML), or null (BINARY, SQLITE, or the
	// module of the format is turned off).
	static Ref<DataSyntaxHighlighter> create(DataTable::Format p_format);
	static void register_factory(DataTable::Format p_format, Factory p_factory);
	static void unregister_factory(DataTable::Format p_format);
};

// Highlighters over a CodeHighlighter (regions, keywords) with an optional colored key or section at the start of a line.
class DataCodeSyntaxHighlighter : public DataSyntaxHighlighter {
	GDCLASS(DataCodeSyntaxHighlighter, DataSyntaxHighlighter)

	Ref<CodeHighlighter> highlighter;

protected:
	// Adds the regions and keywords of the format. The symbol, number and member colors are set before.
	virtual void _setup(CodeHighlighter *p_highlighter) {}
	// Returns the end column of the key or section of `p_line` and sets its start, or -1 if there is none.
	virtual int _find_key(const String &p_line, int &r_start, bool &r_section) const { return -1; }
	// The colors of the function style and of the member style (a format may use the plain text color).
	virtual Color _get_function_color() const { return colors.text; }
	virtual Color _get_member_color() const { return colors.text; }
	virtual Color _get_key_color() const { return colors.member; }
	virtual Color _get_section_color() const { return colors.function; }

public:
	virtual void _update_cache() override;
	virtual void _clear_highlighting_cache() override;
	virtual Dictionary _get_line_syntax_highlighting_impl(int p_line) override;

	DataCodeSyntaxHighlighter();
};

class JSONSyntaxHighlighter : public DataCodeSyntaxHighlighter {
	GDCLASS(JSONSyntaxHighlighter, DataCodeSyntaxHighlighter)

protected:
	virtual void _setup(CodeHighlighter *p_highlighter) override;
};

// The INI / ConfigFile rules (also fit `.tscn`, `.tres` and `project.godot`).
class INISyntaxHighlighter : public DataCodeSyntaxHighlighter {
	GDCLASS(INISyntaxHighlighter, DataCodeSyntaxHighlighter)

protected:
	virtual void _setup(CodeHighlighter *p_highlighter) override;
	virtual Color _get_function_color() const override { return colors.base_type; } // Types such as `Vector2()`.
};

// Base of highlighters whose lines depend on the end state of the previous line (a quoted CSV cell or an XML comment
// over several lines). End states are computed in line order and dropped from an edited line on.
class DataLineStateSyntaxHighlighter : public DataSyntaxHighlighter {
	GDCLASS(DataLineStateSyntaxHighlighter, DataSyntaxHighlighter)

	LocalVector<int> line_end_states;
	ObjectID connected_text_edit;

	void _lines_edited_from(int p_from_line, int p_to_line);

protected:
	// Adds the colors of `p_line`, which starts in `p_state`, and returns the state at its end (0 = none).
	virtual int _highlight_line(const String &p_line, int p_state, Dictionary &r_colors) const { return 0; }
	static void _set_color(Dictionary &r_colors, int p_column, const Color &p_color);
	// True if `p_line` holds the ASCII `p_text` at `p_column`.
	static bool _has_at(const String &p_line, int p_column, const char *p_text);

public:
	virtual void _update_cache() override;
	virtual void _clear_highlighting_cache() override { line_end_states.clear(); }
	virtual Dictionary _get_line_syntax_highlighting_impl(int p_line) override;
};

class CSVSyntaxHighlighter : public DataLineStateSyntaxHighlighter {
	GDCLASS(CSVSyntaxHighlighter, DataLineStateSyntaxHighlighter)

	static constexpr int COLUMN_COLOR_COUNT = 6;
	char32_t delimiter = ',';

protected:
	virtual int _highlight_line(const String &p_line, int p_state, Dictionary &r_colors) const override;

public:
	virtual void set_delimiter(char32_t p_delimiter) override { delimiter = p_delimiter; }
};

class XMLSyntaxHighlighter : public DataLineStateSyntaxHighlighter {
	GDCLASS(XMLSyntaxHighlighter, DataLineStateSyntaxHighlighter)

	enum State {
		STATE_TEXT,
		STATE_TAG,
		STATE_VALUE_DOUBLE_QUOTED,
		STATE_VALUE_SINGLE_QUOTED,
		STATE_COMMENT,
		STATE_CDATA,
		STATE_DECLARATION,
	};

protected:
	virtual int _highlight_line(const String &p_line, int p_state, Dictionary &r_colors) const override;
};
