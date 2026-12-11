/**************************************************************************/
/*  json_formatter.cpp                                                    */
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

#include "json_formatter.h"

#include "json_reader.h"

#include "core/object/class_db.h"

namespace {

// Walks valid JSON text (JSONReader has checked it) and writes it again.
struct Printer {
	const char *p;
	const char *end;
	LocalVector<char> out;
	String indent;
	bool compact;

	void put(const char *p_text) {
		while (*p_text) {
			out.push_back(*p_text++);
		}
	}
	void newline(int p_depth) {
		if (compact) {
			return;
		}
		out.push_back('\n');
		for (int i = 0; i < p_depth; i++) {
			const CharString chars = indent.utf8();
			for (int j = 0; j < chars.length(); j++) {
				out.push_back(chars[j]);
			}
		}
	}
	void skip_space() {
		while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
			p++;
		}
	}
	void copy_string() {
		out.push_back(*p++);
		while (p < end) {
			const char c = *p++;
			out.push_back(c);
			if (c == '\\' && p < end) {
				out.push_back(*p++);
			} else if (c == '"') {
				return;
			}
		}
	}
	// Whether the container at `p` (on its opening bracket) holds no list or object.
	bool is_simple() const {
		const char *q = p + 1;
		while (q < end) {
			if (*q == '"') {
				q++;
				while (q < end && *q != '"') {
					q += (*q == '\\') ? 2 : 1;
				}
			} else if (*q == '{' || *q == '[') {
				return false;
			} else if (*q == '}' || *q == ']') {
				return true;
			}
			q++;
		}
		return true;
	}
	void value(int p_depth) {
		skip_space();
		if (p >= end) {
			return;
		}
		const char c = *p;
		if (c == '"') {
			copy_string();
			return;
		}
		if (c != '{' && c != '[') {
			while (p < end && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
				out.push_back(*p++);
			}
			return;
		}
		const char close = c == '{' ? '}' : ']';
		const bool simple = is_simple();
		out.push_back(*p++);
		skip_space();
		if (p < end && *p == close) {
			out.push_back(*p++);
			return;
		}
		if (simple && !compact) {
			if (c == '{') {
				out.push_back(' ');
			}
		}
		while (p < end) {
			skip_space();
			if (p >= end) {
				break;
			}
			if (*p == close) {
				p++;
				break;
			}
			if (*p == ',') {
				p++;
				out.push_back(',');
				if (simple && !compact) {
					out.push_back(' ');
				}
				continue;
			}
			if (!simple) {
				newline(p_depth + 1);
			}
			if (c == '{') {
				copy_string();
				skip_space();
				p++; // ':'
				put(compact ? ":" : ": ");
			}
			value(p_depth + 1);
		}
		if (simple) {
			if (c == '{' && !compact) {
				out.push_back(' ');
			}
		} else {
			newline(p_depth);
		}
		out.push_back(close);
	}
};

String _format(const String &p_text, const String &p_indent, bool p_compact) {
	Ref<JSONOptions> plain;
	plain.instantiate();
	Ref<JSONReader> reader = JSONReader::open_text(p_text, plain);
	Variant document;
	if (reader->get_error() != OK || !reader->read_document(document)) {
		const Ref<DataResult> result = reader->get_result();
		ERR_FAIL_V_MSG(String(), vformat("Invalid JSON, line %d, column %d: %s", result->get_error_line(), result->get_error_column(), result->get_error_message()));
	}
	const CharString utf8 = p_text.utf8();
	Printer printer;
	printer.p = utf8.get_data();
	printer.end = printer.p + utf8.length();
	printer.indent = p_indent;
	printer.compact = p_compact;
	if (printer.end - printer.p >= 3 && uint8_t(printer.p[0]) == 0xEF && uint8_t(printer.p[1]) == 0xBB && uint8_t(printer.p[2]) == 0xBF) {
		printer.p += 3;
	}
	printer.value(0);
	if (!p_compact) {
		printer.out.push_back('\n');
	}
	return String::utf8(printer.out.ptr(), printer.out.size());
}

} // namespace

String JSONFormatter::pretty_print(const String &p_text, const Ref<JSONOptions> &p_options) {
	const Ref<JSONOptions> options = JSONOptions::resolve(p_options);
	return _format(p_text, options->get_indent(), options->get_indent().is_empty());
}

String JSONFormatter::minify(const String &p_text) {
	return _format(p_text, String(), true);
}

void JSONFormatter::_bind_methods() {
	ClassDB::bind_static_method("JSONFormatter", D_METHOD("pretty_print", "text", "options"), &JSONFormatter::pretty_print, DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONFormatter", D_METHOD("minify", "text"), &JSONFormatter::minify);
}
