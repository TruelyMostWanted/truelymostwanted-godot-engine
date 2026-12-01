/**************************************************************************/
/*  bench576_toml.cpp                                                     */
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

// Bench of #576 (measurement only): toml++ (TOML_EXCEPTIONS=0) behind the same sink.
// clang-format off
#include <thirdparty/bench/tomlplusplus/toml.hpp>
#include "tests/core/io/bench576.h"
// clang-format on

namespace Bench576 {

int run_tomlpp(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only) {
	toml::parse_result result = toml::parse(std::string_view(d, n));
	if (!result) {
		return 1;
	}
	if (p_parse_only) {
		return 0;
	}
	KeyMap km(s);
	const toml::array *rows = result.table()["Items"].as_array();
	if (rows == nullptr) {
		return 2;
	}
	for (const toml::node &row_node : *rows) {
		const toml::table *row = row_node.as_table();
		if (row == nullptr) {
			continue;
		}
		s->add_row();
		for (auto &&[key, value] : *row) {
			const std::string_view k = key.str();
			const int col = km.find(k.data(), k.size());
			switch (value.type()) {
				case toml::node_type::string: {
					const std::string &text = value.as_string()->get();
					s->set_text(col, text.data(), (uint32_t)text.size());
				} break;
				case toml::node_type::integer:
					s->set_int(col, value.as_integer()->get());
					break;
				case toml::node_type::floating_point:
					s->set_float(col, value.as_floating_point()->get());
					break;
				case toml::node_type::boolean:
					s->set_bool(col, value.as_boolean()->get());
					break;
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
void force_link_bench576_toml() {}
} // namespace ForceLink
