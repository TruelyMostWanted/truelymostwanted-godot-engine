/**************************************************************************/
/*  bench576_small.cpp                                                    */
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

// Bench of #576 (measurement only): wrappers of yyjson, RapidJSON, pugixml, Expat and inih behind the same sink.
// Library headers first: Godot's macros must not reach them.
// clang-format off
#include <string.h>

#define XML_STATIC 1
#define RAPIDJSON_ASSERT(x) ((void)0)
#define RAPIDJSON_SSE2 1
#include <thirdparty/bench/pugixml/pugixml.hpp>
#include <thirdparty/bench/rapidjson/rapidjson/reader.h>
#include <thirdparty/bench/yyjson/yyjson.h>
extern "C" {
#include <thirdparty/bench/expat/expat.h>
#include <thirdparty/bench/inih/ini.h>
}

#include "tests/core/io/bench576.h"
// clang-format on

namespace Bench576 {

int run_yyjson(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only) {
	yyjson_doc *doc = yyjson_read(d, n, 0);
	if (doc == nullptr) {
		return 1;
	}
	if (!p_parse_only) {
		KeyMap km(s);
		yyjson_val *root = yyjson_doc_get_root(doc);
		size_t i, max;
		yyjson_val *row;
		yyjson_arr_foreach(root, i, max, row) {
			s->add_row();
			size_t ki, kmax;
			yyjson_val *key, *val;
			yyjson_obj_foreach(row, ki, kmax, key, val) {
				const int col = km.find(yyjson_get_str(key), yyjson_get_len(key));
				switch (yyjson_get_type(val)) {
					case YYJSON_TYPE_STR:
						s->set_text(col, yyjson_get_str(val), (uint32_t)yyjson_get_len(val));
						break;
					case YYJSON_TYPE_NUM:
						if (yyjson_is_real(val)) {
							s->set_float(col, yyjson_get_real(val));
						} else {
							s->set_int(col, yyjson_get_sint(val));
						}
						break;
					case YYJSON_TYPE_BOOL:
						s->set_bool(col, yyjson_get_bool(val));
						break;
					default:
						break;
				}
			}
		}
	}
	yyjson_doc_free(doc);
	return 0;
}

struct RapidHandler : public rapidjson::BaseReaderHandler<rapidjson::UTF8<>, RapidHandler> {
	DataTableRowSink *s;
	KeyMap km;
	int col = 0;
	explicit RapidHandler(DataTableRowSink *p_sink) :
			s(p_sink), km(p_sink) {}
	bool Null() { return true; }
	bool Bool(bool b) {
		s->set_bool(col, b);
		return true;
	}
	bool Int(int v) {
		s->set_int(col, v);
		return true;
	}
	bool Uint(unsigned v) {
		s->set_int(col, v);
		return true;
	}
	bool Int64(int64_t v) {
		s->set_int(col, v);
		return true;
	}
	bool Uint64(uint64_t v) {
		s->set_int(col, (int64_t)v);
		return true;
	}
	bool Double(double v) {
		s->set_float(col, v);
		return true;
	}
	bool String(const char *p, rapidjson::SizeType len, bool) {
		s->set_text(col, p, len);
		return true;
	}
	bool Key(const char *p, rapidjson::SizeType len, bool) {
		col = km.find(p, len);
		return true;
	}
	bool StartObject() {
		s->add_row();
		return true;
	}
	bool EndObject(rapidjson::SizeType) { return true; }
	bool StartArray() { return true; }
	bool EndArray(rapidjson::SizeType) { return true; }
};

int run_rapidjson(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only) {
	RapidHandler handler(s);
	rapidjson::Reader reader;
	rapidjson::StringStream stream(d);
	return reader.Parse<rapidjson::kParseDefaultFlags>(stream, handler).IsError() ? 1 : 0;
}

int run_pugixml(char *d, size_t n, DataTableRowSink *s, bool p_parse_only) {
	pugi::xml_document doc;
	if (!doc.load_buffer_inplace(d, n, pugi::parse_default)) {
		return 1;
	}
	if (p_parse_only) {
		return 0;
	}
	KeyMap km(s);
	for (pugi::xml_node row = doc.first_child().first_child(); row; row = row.next_sibling()) {
		s->add_row();
		for (pugi::xml_node field = row.first_child(); field; field = field.next_sibling()) {
			const char *name = field.name();
			const char *value = field.child_value();
			emit_typed<false>(s, km.find(name, strlen(name)), value, value + strlen(value));
		}
	}
	return 0;
}

struct ExpatContext {
	DataTableRowSink *s;
	KeyMap km;
	int depth = 0;
	int col = 0;
	LocalVector<char> text;
	explicit ExpatContext(DataTableRowSink *p_sink) :
			s(p_sink), km(p_sink) {}
};

static void XMLCALL expat_start(void *u, const XML_Char *name, const XML_Char **atts) {
	ExpatContext *c = (ExpatContext *)u;
	c->depth++;
	if (c->depth == 2) {
		c->s->add_row();
	} else if (c->depth == 3) {
		c->col = c->km.find(name, strlen(name));
		c->text.clear();
	}
}

static void XMLCALL expat_end(void *u, const XML_Char *name) {
	ExpatContext *c = (ExpatContext *)u;
	if (c->depth == 3) {
		emit_typed<false>(c->s, c->col, c->text.ptr(), c->text.ptr() + c->text.size());
	}
	c->depth--;
}

static void XMLCALL expat_chars(void *u, const XML_Char *b, int len) {
	ExpatContext *c = (ExpatContext *)u;
	if (c->depth == 3) {
		const uint32_t at = c->text.size();
		c->text.resize(at + len);
		memcpy(c->text.ptr() + at, b, len);
	}
}

int run_expat(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only) {
	ExpatContext ctx(s);
	XML_Parser parser = XML_ParserCreate(nullptr);
	XML_SetUserData(parser, &ctx);
	XML_SetElementHandler(parser, expat_start, expat_end);
	XML_SetCharacterDataHandler(parser, expat_chars);
	const int ok = XML_Parse(parser, d, (int)n, 1);
	XML_ParserFree(parser);
	return ok == XML_STATUS_OK ? 0 : 1;
}

struct IniContext {
	DataTableRowSink *s;
	KeyMap km;
	char section[64] = { 0 };
	LocalVector<char> scratch;
	explicit IniContext(DataTableRowSink *p_sink) :
			s(p_sink), km(p_sink) {}
};

static int inih_handler(void *u, const char *section, const char *name, const char *value) {
	IniContext *c = (IniContext *)u;
	if (strcmp(section, c->section) != 0) {
		strncpy(c->section, section, 63);
		c->s->add_row();
	}
	emit_auto<false>(c->s, c->km.find(name, strlen(name)), value, value + strlen(value), c->scratch);
	return 1;
}

int run_inih(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only) {
	IniContext ctx(s);
	return ini_parse_string(d, inih_handler, &ctx);
}

} // namespace Bench576

// Linked into the tests (see tests/test_builders.py).
namespace ForceLink {
void force_link_bench576_small() {}
} // namespace ForceLink
