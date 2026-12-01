/**************************************************************************/
/*  bench576.h                                                            */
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

// Bench of #576 (measurement only, never merged): shared helpers of the A+/A++ scanners and the library wrappers.

#include "core/io/data_table_codec.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

#include <thirdparty/bench/fast_float/fast_float/fast_float.h>

#include <emmintrin.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

// SSE2 search of one byte (the structural scan of A+++): 16 bytes per step.
template <bool SIMD>
inline const char *find_char(const char *p, const char *e, char c) {
	if (SIMD) {
		const __m128i needle = _mm_set1_epi8(c);
		while (p + 16 <= e) {
			const int mask = _mm_movemask_epi8(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)p), needle));
			if (mask != 0) {
				unsigned long idx = 0;
				for (; !((mask >> idx) & 1); idx++) {
				}
				return p + idx;
			}
			p += 16;
		}
		for (; p < e; p++) {
			if (*p == c) {
				return p;
			}
		}
		return nullptr;
	}
	return (const char *)memchr(p, c, (size_t)(e - p));
}

// UTF-8 validation with an SSE2 ASCII fast path (stands in for simdutf, which is not vendored): true if valid.
inline bool validate_utf8(const char *d, size_t n) {
	const unsigned char *p = (const unsigned char *)d, *e = p + n;
	while (p < e) {
		if (p + 16 <= e && _mm_movemask_epi8(_mm_loadu_si128((const __m128i *)p)) == 0) {
			p += 16;
			continue;
		}
		const unsigned char c = *p;
		int extra = c < 0x80 ? 0 : (c >> 5) == 6 ? 1
				: (c >> 4) == 14				 ? 2
				: (c >> 3) == 30				 ? 3
												 : -1;
		if (extra < 0 || p + extra >= e) {
			return false;
		}
		for (int i = 1; i <= extra; i++) {
			if ((p[i] & 0xC0) != 0x80) {
				return false;
			}
		}
		p += extra + 1;
	}
	return true;
}

namespace Bench576 {

// The column types of the 10-column Item table, by column index: 0 INT, 1 STRING, 2 FLOAT, 3 BOOL.
static const uint8_t kTypes[10] = { 0, 1, 2, 3, 2, 0, 1, 1, 0, 1 };

// Typed columnar sink: the same for every variant (A, A+, A++, libraries), so L is comparable.
class ColumnarSink : public DataTableRowSink {
public:
	LocalVector<int64_t> ints[10];
	LocalVector<double> floats[10];
	LocalVector<uint8_t> bools[10];
	LocalVector<char> chars[10];
	LocalVector<uint32_t> ends[10];
	HashMap<StringName, int> names;
	int64_t rows = 0;
	virtual int add_column(const StringName &p_name, Variant::Type p_type = Variant::NIL) override {
		HashMap<StringName, int>::Iterator it = names.find(p_name);
		if (it) {
			return it->value;
		}
		const int index = MIN((int)names.size(), 9);
		names.insert(p_name, index);
		return index;
	}
	virtual void add_row() override { rows++; }
	void put_text(int c, const char *p, uint32_t n) {
		const uint32_t at = chars[c].size();
		chars[c].resize(at + n);
		memcpy(chars[c].ptr() + at, p, n);
		ends[c].push_back(at + n);
	}
	virtual void set_int(int c, int64_t v) override {
		switch (kTypes[c]) {
			case 0:
				ints[c].push_back(v);
				break;
			case 2:
				floats[c].push_back((double)v);
				break;
			case 3:
				bools[c].push_back(v != 0);
				break;
			default: {
				const CharString u = itos(v).utf8();
				put_text(c, u.get_data(), u.length());
			}
		}
	}
	virtual void set_float(int c, double v) override {
		switch (kTypes[c]) {
			case 0:
				ints[c].push_back((int64_t)v);
				break;
			case 2:
				floats[c].push_back(v);
				break;
			case 3:
				bools[c].push_back(v != 0);
				break;
			default: {
				const CharString u = String::num(v).utf8();
				put_text(c, u.get_data(), u.length());
			}
		}
	}
	virtual void set_bool(int c, bool v) override {
		switch (kTypes[c]) {
			case 0:
				ints[c].push_back(v);
				break;
			case 2:
				floats[c].push_back(v);
				break;
			case 3:
				bools[c].push_back(v);
				break;
			default:
				put_text(c, v ? "true" : "false", v ? 4 : 5);
		}
	}
	virtual void set_text(int c, const char *p, uint32_t n) override {
		if (kTypes[c] == 1) {
			put_text(c, p, n);
			return;
		}
		const String s = String::utf8(p, n); // today's conversion of cell text (CSV/XML readers): through a String
		switch (kTypes[c]) {
			case 0:
				ints[c].push_back(s.to_int());
				break;
			case 2:
				floats[c].push_back(s.to_float());
				break;
			default:
				bools[c].push_back(s == "true");
				break;
		}
	}
	virtual void set_cell(int c, const Variant &v) override {
		switch (kTypes[c]) {
			case 0:
				ints[c].push_back((int64_t)v);
				break;
			case 2:
				floats[c].push_back((double)v);
				break;
			case 3:
				bools[c].push_back((bool)v);
				break;
			default: {
				const CharString u = String(v).utf8();
				put_text(c, u.get_data(), u.length());
			}
		}
	}
};

// Counts instead of storing (mode P).
class NullSink : public DataTableRowSink {
public:
	int64_t sum = 0;
	int64_t rows = 0;
	int columns = 0;
	HashMap<StringName, int> names;
	virtual int add_column(const StringName &p_name, Variant::Type p_type = Variant::NIL) override {
		HashMap<StringName, int>::Iterator it = names.find(p_name);
		if (it) {
			return it->value;
		}
		names.insert(p_name, columns);
		return columns++;
	}
	virtual void add_row() override { rows++; }
	virtual void set_cell(int c, const Variant &v) override { sum += c + (int)v.get_type(); }
	virtual void set_int(int c, int64_t v) override { sum += v + c; }
	virtual void set_float(int c, double v) override { sum += (int64_t)v + c; }
	virtual void set_bool(int c, bool v) override { sum += v + c; }
	virtual void set_text(int c, const char *p, uint32_t n) override { sum += n + c + (n ? p[0] : 0); }
};

template <bool FAST>
inline double to_double(const char *p, const char *e) {
	if (FAST) {
		double d = 0;
		fast_float::from_chars(p, e, d);
		return d;
	}
	char buf[64];
	size_t n = (size_t)(e - p);
	if (n > 63) {
		n = 63;
	}
	memcpy(buf, p, n);
	buf[n] = 0;
	return strtod(buf, nullptr);
}

inline int64_t to_int(const char *p, const char *e) {
	bool neg = false;
	if (p < e && (*p == '-' || *p == '+')) {
		neg = *p == '-';
		p++;
	}
	int64_t v = 0;
	while (p < e && *p >= '0' && *p <= '9') {
		v = v * 10 + (*p++ - '0');
	}
	return neg ? -v : v;
}

// Keys of a record to column indexes; the first lookups go through the sink.
struct KeyMap {
	DataTableRowSink *sink;
	char names[16][32];
	uint8_t lens[16];
	int cols[16];
	int count = 0;
	int find(const char *p, size_t n) {
		for (int i = 0; i < count; i++) {
			if (lens[i] == n && memcmp(names[i], p, n) == 0) {
				return cols[i];
			}
		}
		const int column = sink->add_column(StringName(String::utf8(p, (int)n)), Variant::NIL);
		if (count < 16 && n < 32) {
			memcpy(names[count], p, n);
			lens[count] = (uint8_t)n;
			cols[count++] = column;
		}
		return column;
	}
	explicit KeyMap(DataTableRowSink *p_sink) :
			sink(p_sink) {}
};

// Text of a quoted string (without the quotes) with escapes; a slice when there is no backslash.
inline void emit_string(DataTableRowSink *s, int col, const char *p, const char *e, LocalVector<char> &scratch) {
	if (memchr(p, '\\', (size_t)(e - p)) == nullptr) {
		s->set_text(col, p, (uint32_t)(e - p));
		return;
	}
	scratch.clear();
	while (p < e) {
		if (*p == '\\' && p + 1 < e) {
			p++;
			switch (*p) {
				case 'n':
					scratch.push_back('\n');
					break;
				case 't':
					scratch.push_back('\t');
					break;
				case 'r':
					scratch.push_back('\r');
					break;
				case 'u':
					scratch.push_back('?');
					p += 4;
					break;
				default:
					scratch.push_back(*p);
			}
			p++;
		} else {
			scratch.push_back(*p++);
		}
	}
	s->set_text(col, scratch.ptr(), (uint32_t)scratch.size());
}

// A value the syntax types: "text", true/false, number, else plain text (YAML).
template <bool FAST>
inline void emit_auto(DataTableRowSink *s, int col, const char *p, const char *e, LocalVector<char> &scratch) {
	const size_t n = (size_t)(e - p);
	if (n == 0) {
		s->set_text(col, p, 0);
		return;
	}
	if (*p == '"' && n >= 2 && e[-1] == '"') {
		emit_string(s, col, p + 1, e - 1, scratch);
		return;
	}
	if (n == 4 && memcmp(p, "true", 4) == 0) {
		s->set_bool(col, true);
		return;
	}
	if (n == 5 && memcmp(p, "false", 5) == 0) {
		s->set_bool(col, false);
		return;
	}
	if ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+') {
		bool is_float = false;
		bool ok = true;
		for (const char *q = p; q < e; q++) {
			const char c = *q;
			if (c == '.' || c == 'e' || c == 'E') {
				is_float = true;
			} else if (!((c >= '0' && c <= '9') || c == '-' || c == '+')) {
				ok = false;
				break;
			}
		}
		if (ok) {
			if (is_float) {
				s->set_float(col, to_double<FAST>(p, e));
			} else {
				s->set_int(col, to_int(p, e));
			}
			return;
		}
	}
	s->set_text(col, p, (uint32_t)n);
}

// Cell text of a format without types (CSV, XML): converted by the column type of the table.
template <bool FAST>
inline void emit_typed(DataTableRowSink *s, int col, const char *p, const char *e) {
	switch (kTypes[col < 10 ? col : 9]) {
		case 0:
			s->set_int(col, to_int(p, e));
			break;
		case 2:
			s->set_float(col, to_double<FAST>(p, e));
			break;
		case 3:
			s->set_bool(col, e - p == 4 && memcmp(p, "true", 4) == 0);
			break;
		default:
			s->set_text(col, p, (uint32_t)(e - p));
	}
}

inline const char *skip_ws(const char *p, const char *e) {
	while (p < e && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
		p++;
	}
	return p;
}
inline const char *trim_end(const char *b, const char *e) {
	while (e > b && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) {
		e--;
	}
	return e;
}

// A+ / A++ scanners on UTF-8 slices of the file buffer (NUL padded). Written for the dialect the writers produce.
template <bool FAST>
void scan_csv(const char *d, size_t n, DataTableRowSink *s, bool header = true) {
	const char *p = d, *e = d + n;
	LocalVector<char> scratch;
	while (header && p < e && *p != '\n') {
		const char *f = p;
		while (p < e && *p != ',' && *p != '\n' && *p != '\r') {
			p++;
		}
		s->add_column(StringName(String::utf8(f, (int)(p - f))), Variant::NIL);
		if (p < e && *p == ',') {
			p++;
		}
		if (p < e && *p == '\r') {
			p++;
		}
	}
	if (header) {
		p++;
	}
	while (p < e) {
		if (*p == '\n' || *p == '\r') {
			p++;
			continue;
		}
		s->add_row();
		int col = 0;
		for (;;) {
			const char *f;
			const char *fe;
			if (p < e && *p == '"') {
				p++;
				f = p;
				bool escaped = false;
				for (;;) {
					const char *q = (const char *)memchr(p, '"', (size_t)(e - p));
					if (q == nullptr) {
						p = e;
						break;
					}
					if (q + 1 < e && q[1] == '"') {
						escaped = true;
						p = q + 2;
						continue;
					}
					p = q;
					break;
				}
				fe = p;
				if (p < e) {
					p++;
				}
				if (escaped) {
					scratch.clear();
					for (const char *q = f; q < fe; q++) {
						scratch.push_back(*q);
						if (*q == '"') {
							q++;
						}
					}
					emit_typed<FAST>(s, col, scratch.ptr(), scratch.ptr() + scratch.size());
				} else {
					emit_typed<FAST>(s, col, f, fe);
				}
			} else {
				f = p;
				while (p < e && *p != ',' && *p != '\n' && *p != '\r') {
					p++;
				}
				emit_typed<FAST>(s, col, f, p);
			}
			col++;
			if (p < e && *p == ',') {
				p++;
				continue;
			}
			break;
		}
	}
}

template <bool FAST, bool SIMD = false>
void scan_json(const char *d, size_t n, DataTableRowSink *s) {
	const char *p = d, *e = d + n;
	KeyMap km(s);
	LocalVector<char> scratch;
	while (p < e) {
		if (*p != '{') {
			p++;
			continue;
		}
		s->add_row();
		p++;
		for (;;) {
			p = skip_ws(p, e);
			while (p < e && *p == ',') {
				p = skip_ws(p + 1, e);
			}
			if (p >= e || *p == '}') {
				p++;
				break;
			}
			if (*p != '"') {
				p++;
				continue;
			}
			const char *k = ++p;
			p = find_char<SIMD>(p, e, '"');
			if (p == nullptr) {
				return;
			}
			const int col = km.find(k, (size_t)(p - k));
			p = skip_ws(p + 1, e);
			if (p < e && *p == ':') {
				p = skip_ws(p + 1, e);
			}
			if (p < e && *p == '"') {
				const char *v = ++p;
				while (p < e && *p != '"') {
					p += (*p == '\\') ? 2 : 1;
				}
				emit_string(s, col, v, p, scratch);
				p++;
			} else {
				const char *v = p;
				while (p < e && *p != ',' && *p != '}' && *p != ']' && *p != '\n' && *p != ' ' && *p != '\r') {
					p++;
				}
				emit_auto<FAST>(s, col, v, p, scratch);
			}
		}
	}
}

enum LineKind {
	KIND_INI,
	KIND_TOML,
	KIND_YAML
};

// INI, TOML and YAML of the dialect: one record per header ([x] / [[x]] / "- "), one "key sep value" per line.
template <bool FAST, int KIND, bool SIMD = false>
void scan_lines(const char *d, size_t n, DataTableRowSink *s) {
	const char *p = d, *e = d + n;
	KeyMap km(s);
	LocalVector<char> scratch;
	const char sep_char = KIND == KIND_YAML ? ':' : '=';
	while (p < e) {
		const char *le = find_char<SIMD>(p, e, '\n');
		if (le == nullptr) {
			le = e;
		}
		const char *q = p;
		p = le + 1;
		while (q < le && (*q == ' ' || *q == '\t')) {
			q++;
		}
		const char *qe = trim_end(q, le);
		if (q >= qe || *q == '#' || *q == ';') {
			continue;
		}
		if (KIND != KIND_YAML && *q == '[') {
			s->add_row();
			continue;
		}
		if (KIND == KIND_YAML && qe - q >= 2 && q[0] == '-' && q[1] == ' ') {
			s->add_row();
			q += 2;
			while (q < qe && *q == ' ') {
				q++;
			}
		}
		const char *sep = (const char *)memchr(q, sep_char, (size_t)(qe - q));
		if (sep == nullptr) {
			continue;
		}
		const char *ke = trim_end(q, sep);
		const char *v = sep + 1;
		while (v < qe && (*v == ' ' || *v == '\t')) {
			v++;
		}
		if (v >= qe) {
			continue;
		}
		emit_auto<FAST>(s, km.find(q, (size_t)(ke - q)), v, qe, scratch);
	}
}

inline void xml_decode(const char *p, const char *te, LocalVector<char> &scratch) {
	scratch.clear();
	for (const char *q = p; q < te;) {
		if (*q == '&') {
			const char *semi = (const char *)memchr(q, ';', (size_t)(te - q));
			if (semi != nullptr) {
				const size_t l = (size_t)(semi - q - 1);
				char c = '?';
				if (l == 4 && memcmp(q + 1, "quot", 4) == 0) {
					c = '"';
				} else if (l == 3 && memcmp(q + 1, "amp", 3) == 0) {
					c = '&';
				} else if (l == 2 && memcmp(q + 1, "lt", 2) == 0) {
					c = '<';
				} else if (l == 2 && memcmp(q + 1, "gt", 2) == 0) {
					c = '>';
				} else if (l == 4 && memcmp(q + 1, "apos", 4) == 0) {
					c = '\'';
				}
				scratch.push_back(c);
				q = semi + 1;
				continue;
			}
		}
		scratch.push_back(*q++);
	}
}

template <bool FAST>
void scan_xml(const char *d, size_t n, DataTableRowSink *s, int depth0 = 0) {
	const char *p = d, *e = d + n;
	KeyMap km(s);
	LocalVector<char> scratch;
	int depth = depth0;
	while (p < e) {
		const char *lt = (const char *)memchr(p, '<', (size_t)(e - p));
		if (lt == nullptr) {
			break;
		}
		p = lt + 1;
		if (p < e && (*p == '?' || *p == '!')) {
			p = (const char *)memchr(p, '>', (size_t)(e - p));
			if (p == nullptr) {
				break;
			}
			p++;
			continue;
		}
		if (p < e && *p == '/') {
			depth--;
			p = (const char *)memchr(p, '>', (size_t)(e - p));
			if (p == nullptr) {
				break;
			}
			p++;
			continue;
		}
		const char *name = p;
		while (p < e && *p != '>' && *p != ' ' && *p != '/') {
			p++;
		}
		const char *name_end = p;
		p = (const char *)memchr(p, '>', (size_t)(e - p));
		if (p == nullptr) {
			break;
		}
		p++;
		depth++;
		if (depth == 2) {
			s->add_row();
		} else if (depth == 3) {
			const char *te = (const char *)memchr(p, '<', (size_t)(e - p));
			if (te == nullptr) {
				break;
			}
			const int col = km.find(name, (size_t)(name_end - name));
			if (memchr(p, '&', (size_t)(te - p)) != nullptr) {
				xml_decode(p, te, scratch);
				emit_typed<FAST>(s, col, scratch.ptr(), scratch.ptr() + scratch.size());
			} else {
				emit_typed<FAST>(s, col, p, te);
			}
			p = te;
		}
	}
}

// Library wrappers (one translation unit per library). `p_parse_only` skips the walk of the DOM libraries.
int run_yyjson(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only);
int run_simdjson(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only);
int run_rapidjson(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only);
int run_pugixml(char *d, size_t n, DataTableRowSink *s, bool p_parse_only);
int run_expat(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only);
int run_rapidyaml(char *d, size_t n, DataTableRowSink *s, bool p_parse_only);
int run_tomlpp(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only);
int run_inih(const char *d, size_t n, DataTableRowSink *s, bool p_parse_only);

} // namespace Bench576
