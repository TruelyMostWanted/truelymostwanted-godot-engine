/**************************************************************************/
/*  data_rows_bench.cpp                                                   */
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

#ifdef TOOLS_ENABLED

#include "core/io/data_rows_bench.h"

#include "core/io/data_table.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"

namespace {

class BenchSink : public DataTableRowSink {
public:
	enum Mode {
		MODE_PARSE,
		MODE_OBJECTS,
		MODE_FLYWEIGHT,
	};

private:
	struct Column {
		StringName name;
		Variant::Type type = Variant::NIL;
		bool ignored = false;
	};

	Mode mode = MODE_PARSE;
	StringName native;
	Ref<Script> script;
	HashMap<StringName, Variant::Type> property_types;
	LocalVector<Column> columns;
	Array result;
	Ref<RefCounted> current;

	Ref<RefCounted> _instantiate() {
		Ref<RefCounted> element(Object::cast_to<RefCounted>(ClassDB::instantiate(native)));
		if (element.is_valid() && script.is_valid()) {
			element->set_script(script);
		}
		return element;
	}

	_FORCE_INLINE_ void _write(Column &p_column, const Variant &p_value) {
		if (current.is_valid()) {
			current->set(p_column.name, p_value);
		}
	}

public:
	int64_t checksum = 0;
	int64_t rows = 0;

	Error init(const Variant &p_row_class, Mode p_mode) {
		mode = p_mode;
		if (p_row_class.get_type() == Variant::OBJECT) {
			script = p_row_class;
			ERR_FAIL_COND_V(script.is_null(), ERR_INVALID_PARAMETER);
			native = script->get_instance_base_type();
		} else {
			native = p_row_class;
		}
		ERR_FAIL_COND_V_MSG(!ClassDB::class_exists(native) || !ClassDB::can_instantiate(native), ERR_INVALID_PARAMETER, "The row class is not instantiable.");
		const Ref<RefCounted> sample = _instantiate();
		ERR_FAIL_COND_V(sample.is_null(), ERR_CANT_CREATE);
		List<PropertyInfo> properties;
		sample->get_property_list(&properties);
		for (const PropertyInfo &info : properties) {
			if ((info.usage & PROPERTY_USAGE_STORAGE) && info.name != StringName("script") && !String(info.name).begins_with("metadata/") && !ClassDB::has_property(Resource::get_class_static(), info.name)) {
				property_types.insert(info.name, info.type);
			}
		}
		if (mode == MODE_OBJECTS) {
			result.set_typed(Variant::OBJECT, native, script);
		} else if (mode == MODE_FLYWEIGHT) {
			current = _instantiate();
		}
		return OK;
	}

	Dictionary get_expected_columns() const {
		Dictionary expected;
		for (const KeyValue<StringName, Variant::Type> &entry : property_types) {
			expected[String(entry.key)] = int(entry.value);
		}
		return expected;
	}

	Array get_result() const { return result; }

	virtual int add_column(const StringName &p_name, Variant::Type) override {
		for (uint32_t i = 0; i < columns.size(); i++) {
			if (columns[i].name == p_name) {
				return i;
			}
		}
		Column column;
		column.name = p_name;
		const Variant::Type *type = property_types.getptr(p_name);
		column.ignored = type == nullptr;
		column.type = type != nullptr ? *type : Variant::NIL;
		columns.push_back(column);
		return columns.size() - 1;
	}

	virtual void add_row() override {
		rows++;
		if (mode == MODE_OBJECTS) {
			current = _instantiate();
			result.push_back(current);
		}
	}

	virtual void set_cell(int p_column, const Variant &p_value) override {
		Column &column = columns[p_column];
		if (column.ignored) {
			return;
		}
		Variant value;
		if (p_value.get_type() == column.type) {
			value = p_value;
		} else if (!DataTableColumn::coerce(column.type, p_value, value)) {
			return;
		}
		if (column.type == Variant::INT) {
			checksum += int64_t(value);
		} else if (column.type == Variant::STRING) {
			checksum += String(value).length();
		}
		if (mode != MODE_PARSE) {
			_write(column, value);
		}
	}

	virtual void set_int(int p_column, int64_t p_value) override {
		Column &column = columns[p_column];
		if (column.ignored) {
			return;
		}
		if (column.type != Variant::INT) {
			set_cell(p_column, p_value);
			return;
		}
		checksum += p_value;
		if (mode != MODE_PARSE) {
			_write(column, p_value);
		}
	}

	virtual void set_text(int p_column, const char *p_utf8, uint32_t p_length) override {
		Column &column = columns[p_column];
		if (column.ignored) {
			return;
		}
		switch (column.type) {
			case Variant::INT: {
				uint32_t i = 0;
				bool negative = false;
				if (i < p_length && (p_utf8[i] == '-' || p_utf8[i] == '+')) {
					negative = p_utf8[i] == '-';
					i++;
				}
				int64_t value = 0;
				bool plain = i < p_length;
				for (; i < p_length; i++) {
					if (p_utf8[i] < '0' || p_utf8[i] > '9') {
						plain = false;
						break;
					}
					value = value * 10 + (p_utf8[i] - '0');
				}
				if (!plain) {
					set_cell(p_column, String::utf8(p_utf8, p_length));
					return;
				}
				set_int(p_column, negative ? -value : value);
			} break;
			case Variant::STRING: {
				checksum += p_length;
				if (mode != MODE_PARSE) {
					_write(column, String::utf8(p_utf8, p_length));
				}
			} break;
			default:
				set_cell(p_column, String::utf8(p_utf8, p_length));
		}
	}
};

} // namespace

Error DataRowsBench::read_file(const String &p_path, const Dictionary &p_expected_columns, DataTableRowSink &r_sink) {
	DataTableCodecContext context = DataTable::_make_context(Ref<SerializerOptions>());
	context.expected_columns = p_expected_columns;
	const DataTableCodec *codec = nullptr;
	return DataTable::_read_file(p_path, context, r_sink, codec);
}

int64_t DataRowsBench::parse_only(const String &p_path, const Variant &p_row_class) {
	BenchSink sink;
	ERR_FAIL_COND_V(sink.init(p_row_class, BenchSink::MODE_PARSE) != OK, -1);
	ERR_FAIL_COND_V(read_file(p_path, sink.get_expected_columns(), sink) != OK, -1);
	return sink.checksum + sink.rows;
}

Array DataRowsBench::load_objects(const String &p_path, const Variant &p_row_class) {
	BenchSink sink;
	ERR_FAIL_COND_V(sink.init(p_row_class, BenchSink::MODE_OBJECTS) != OK, Array());
	ERR_FAIL_COND_V(read_file(p_path, sink.get_expected_columns(), sink) != OK, Array());
	return sink.get_result();
}

int64_t DataRowsBench::iterate(const String &p_path, const Variant &p_row_class) {
	BenchSink sink;
	ERR_FAIL_COND_V(sink.init(p_row_class, BenchSink::MODE_FLYWEIGHT) != OK, -1);
	ERR_FAIL_COND_V(read_file(p_path, sink.get_expected_columns(), sink) != OK, -1);
	return sink.checksum + sink.rows;
}

void DataRowsBench::_bind_methods() {
	ClassDB::bind_static_method("DataRowsBench", D_METHOD("parse_only", "path", "row_class"), &DataRowsBench::parse_only);
	ClassDB::bind_static_method("DataRowsBench", D_METHOD("load_objects", "path", "row_class"), &DataRowsBench::load_objects);
	ClassDB::bind_static_method("DataRowsBench", D_METHOD("iterate", "path", "row_class"), &DataRowsBench::iterate);
}

#define BENCH_ROW_BIND(m_type, m_name, m_property) \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &BenchRow::set_##m_name); \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &BenchRow::get_##m_name); \
	ADD_PROPERTY(PropertyInfo(m_type, m_property), "set_" #m_name, "get_" #m_name);

void BenchRow::_bind_methods() {
	BENCH_ROW_BIND(Variant::INT, id, "Id")
	BENCH_ROW_BIND(Variant::STRING, item_name, "Name")
	BENCH_ROW_BIND(Variant::STRING, description, "Description")
	BENCH_ROW_BIND(Variant::INT, item_level, "ItemLevel")
	BENCH_ROW_BIND(Variant::INT, buy_price, "BuyPrice")
	BENCH_ROW_BIND(Variant::INT, sell_price, "SellPrice")
	BENCH_ROW_BIND(Variant::INT, required_level, "RequiredLevel")
	BENCH_ROW_BIND(Variant::INT, item_type, "ItemType")
	BENCH_ROW_BIND(Variant::INT, rarity, "Rarity")
	BENCH_ROW_BIND(Variant::INT, max_stack_size, "MaxStackSize")
}

#undef BENCH_ROW_BIND

#endif // TOOLS_ENABLED
