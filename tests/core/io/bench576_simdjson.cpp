/**************************************************************************/
/*  bench576_simdjson.cpp                                                 */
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

// Bench of #576 (measurement only): simdjson (On Demand, error codes, no exceptions) behind the same sink.
// clang-format off
#include <thirdparty/bench/simdjson/simdjson.h>
#include "tests/core/io/bench576.h"
// clang-format on

namespace Bench576 {

int run_simdjson(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only) {
	using namespace simdjson;
	static ondemand::parser parser; // reused between calls, like a user would
	ondemand::document doc;
	if (parser.iterate(d, n, n + SIMDJSON_PADDING).get(doc)) {
		return 1;
	}
	ondemand::array rows;
	if (doc.get_array().get(rows)) {
		return 2;
	}
	KeyMap km(s);
	for (auto row_result : rows) {
		ondemand::object row;
		if (row_result.get_object().get(row)) {
			return 3;
		}
		s->add_row();
		for (auto field_result : row) {
			ondemand::field field;
			if (std::move(field_result).get(field)) {
				return 4;
			}
			std::string_view key;
			if (field.unescaped_key().get(key)) {
				return 5;
			}
			const int col = km.find(key.data(), key.size());
			ondemand::value value = field.value();
			ondemand::json_type type;
			if (value.type().get(type)) {
				return 6;
			}
			switch (type) {
				case ondemand::json_type::string: {
					std::string_view text;
					if (value.get_string().get(text)) {
						return 7;
					}
					s->set_text(col, text.data(), (uint32_t)text.size());
				} break;
				case ondemand::json_type::number: {
					ondemand::number number;
					if (value.get_number().get(number)) {
						return 8;
					}
					if (number.is_double()) {
						s->set_float(col, number.get_double());
					} else {
						s->set_int(col, number.get_int64());
					}
				} break;
				case ondemand::json_type::boolean: {
					bool b = false;
					if (value.get_bool().get(b)) {
						return 9;
					}
					s->set_bool(col, b);
				} break;
				default:
					break;
			}
		}
	}
	return 0;
}

} // namespace Bench576

// Linked into the tests (see tests/test_builders.py).
namespace ForceLink {
void force_link_bench576_simdjson() {}
} // namespace ForceLink
