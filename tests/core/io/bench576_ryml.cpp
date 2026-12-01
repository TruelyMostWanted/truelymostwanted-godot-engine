/**************************************************************************/
/*  bench576_ryml.cpp                                                     */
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

// Bench of #576 (measurement only): rapidyaml (single header, in-place parse) behind the same sink.
#define RYML_SINGLE_HDR_DEFINE_NOW
// clang-format off
#include <thirdparty/bench/rapidyaml/rapidyaml.v0.16.0.singlehdr.hpp>
#include "tests/core/io/bench576.h"
// clang-format on

namespace Bench576 {

int run_rapidyaml(char *d, size_t n, DataTableRowSink *s, bool p_parse_only) {
	ryml::Tree tree = ryml::parse_in_place(ryml::substr(d, n));
	if (p_parse_only) {
		return 0;
	}
	KeyMap km(s);
	LocalVector<char> scratch;
	ryml::ConstNodeRef items = tree.rootref().first_child();
	for (ryml::ConstNodeRef row : items.children()) {
		s->add_row();
		for (ryml::ConstNodeRef field : row.children()) {
			const c4::csubstr key = field.key();
			const c4::csubstr value = field.val();
			emit_auto<false>(s, km.find(key.str, key.len), value.str, value.str + value.len, scratch);
		}
	}
	return 0;
}

} // namespace Bench576

// Linked into the tests (see tests/test_builders.py).
namespace ForceLink {
void force_link_bench576_ryml() {}
} // namespace ForceLink
