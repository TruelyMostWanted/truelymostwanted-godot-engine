/**************************************************************************/
/*  data_mapper.h                                                         */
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

#include "core/io/data_mapper_options.h"
#include "core/io/data_result.h"
#include "core/object/object.h"
#include "core/object/script_language.h"
#include "core/os/rw_lock.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/callable.h"

// Maps objects, typed arrays, typed dictionaries and resources to plain values (Dictionary, Array, String, numbers,
// booleans, null) and back. The type comes from the call, never from the data. A core singleton like ClassDB; it runs
// nothing, so it is not a server (#829, named exception in truely/CONVENTIONS.md).
class DataMapper : public Object {
	GDCLASS(DataMapper, Object);

	static DataMapper *singleton;

public:
	// C++ only: the rules of a format that has more kinds of values than plain data (RON), for one call. The mapper goes through
	// the objects and lists, this decides the form of each value. A value the next save could not write back is an error.
	class ValueForms {
	public:
		struct Variable {
			Variant::Type type = Variant::NIL; // As declared; NIL: no type, or not known.
			Variant::Type key_type = Variant::NIL; // Of a Dictionary.
			Variant::Type element_type = Variant::NIL;
			bool is_enum = false; // Without constants: its names are not known.
			bool is_flags = false;
			LocalVector<Pair<String, int64_t>> constants; // With the names as they are declared.
			const Object *owner = nullptr; // The object that has the variable, null outside of one.
			int depth = 0; // Only when saving.
		};

		// Saving: true when `r_value` is finished, else the mapper goes on with it.
		virtual bool write_value(Variant &r_value, const Variable &p_variable, String &r_error) = 0;
		virtual void write_list(const Array &p_values, const String &p_path) = 0; // After its elements.
		virtual void write_object(const Object *p_object, const String &p_path, Dictionary &r_fields) = 0;
		// Loading: changes the value into one the mapper takes. Not called for a class with a converter.
		virtual void read_value(Variant &r_value, const Variable &p_variable, String &r_error) = 0;
		// After its variables are set. `p_unknown`: the fields without a variable.
		virtual void read_object(Object *p_object, const Dictionary &p_values, const Dictionary &p_unknown, String &r_error) = 0;
		virtual ~ValueForms() {}
	};

	// The three enums and the selection of one call, handed down the recursion. The selection is owned by the options.
	struct Settings {
		DataMapperOptions::EnumStyle enum_form = DataMapperOptions::ENUM_FORM_NAME;
		DataMapperOptions::ColorStyle color_form = DataMapperOptions::COLOR_FORM_HEX;
		DataMapperOptions::NameStyle name_case = DataMapperOptions::NAME_CASE_SNAKE;
		const PropertySelection *selection = nullptr;
		// The object whose variables are mapped (a Node of a scene); the hooks below need it. Null: Node variables are unsupported.
		Object *holder = nullptr;
		// The values go into a format that holds no lists (CSV, INI, XML, SQLite): a list of simple values is one text.
		bool text = false;
		// With `text`: the values go into a table that knows its types (Parquet). A value with parts and a Color are one text, bytes
		// stay bytes, and get_shape() names the type of each column (a Variant::Type as int, null if it is not known).
		bool table = false;
		// Saving into a format with a type of its own for it: a PackedByteArray stays bytes instead of Base64 text, a DateTime stays
		// a DateTime instead of ISO text. The key of a dictionary is always text. Not for `text`, where a list is one text.
		bool keep_bytes = false;
		bool keep_dates = false;
		// Null: plain data, as in every format but RON.
		ValueForms *forms = nullptr;
		// Loading from a format where a Dictionary can stand for something else (BSON): called with each Dictionary that goes into a
		// typed variable. It may change the fields, or return why they do not fit. With it a skipped field `$...` is a warning.
		String (*open_record)(Dictionary &r_fields) = nullptr;
	};

	// C++ only hooks for variables that hold a Node. Scene code sets them in register_scene_types() and clears them in
	// unregister_scene_types(); core never includes Node. Both default to null.
	typedef String (*NodeToPathHook)(Object *p_holder, Object *p_node);
	typedef Object *(*PathToNodeHook)(Object *p_holder, const String &p_path);
	static NodeToPathHook node_to_path;
	static PathToNodeHook path_to_node;

	// The variables of `p_object` that a mapping call takes (stored, without engine state), with the enum of integer variables
	// resolved from the getter of an engine class (see DataMapper::_resolve_enum_info).
	static void get_mapped_properties(const Object *p_object, LocalVector<PropertyInfo> &r_properties);
	// The same in two steps, for a caller that takes only some variables and looks each class up once (NodeRecords): the stored
	// variables without the enum, then the enum of one of them; `r_cache` is kept across the calls of one run.
	static void get_stored_properties(const Object *p_object, LocalVector<PropertyInfo> &r_properties);
	static void resolve_enum_info(const Object *p_owner, PropertyInfo &r_info, HashMap<String, String> &r_cache);
	// The enum of an integer variable: the names as the mapper writes them (lower case, without the shared prefix) and the values.
	// False if the variable is no enum. `p_hint_flags` also reads PROPERTY_HINT_FLAGS.
	static bool get_enum_names(const PropertyInfo &p_info, PackedStringArray &r_names, PackedInt64Array &r_values);
	// Column names the flat tables reserve; a variable with one of these names collides.
	static bool is_reserved_name(const String &p_name);
	// Whether a value of this type is written as a record of parts (`x`, `y`, `position.x`, ...), and whether the parts are integers.
	static bool has_parts(Variant::Type p_type);
	static bool has_integer_parts(Variant::Type p_type);
	// The value as a record of its parts: `{x, y}`, `{position: {x, y}, size: {x, y}}`.
	static Dictionary get_parts(const Variant &p_value);
	// The values of a read as a typed Array of simple values wants them: a list of records `{value: N}` (how a table, a TOML
	// array of tables or an INI section holds one value per row) gives the list of the values. Anything else comes back as is.
	static Variant unwrap_value_records(const Variant &p_values, const Variant &p_type);
	// The one text form of a list of simple values (#810): elements joined by `,`; an element that is empty or holds `,`, `"` or
	// outer spaces is written `"..."` with `"` doubled. A format applies only its own quoting around the whole text.
	static String list_to_text(const Array &p_elements);
	static Array text_to_list(const String &p_text);
	// The shortest text that reads back to the same number, always with a decimal point (`3.5`, `128.0`, `1.0e+20`); `inf`,
	// `-inf`, `nan`. `p_single`: the shortest text for 32 bits (the parts of a Vector2), so 0.3 stays `0.3` (#836).
	static String number_to_text(double p_number, bool p_single = false);
	// A name segment of a flat table column: `.`, `/` and `\` get a `\` in front (a dictionary key like `a.b`), and back.
	static String escape_name(const String &p_name);
	static Vector<String> split_column(const String &p_column);
	// A variable name in the form of `p_case` (snake_case is Godot's to_snake_case()).
	static String convert_name(const String &p_name, DataMapperOptions::NameStyle p_case);
	// The variable of `p_object` that a column or key `p_name` stands for, in any name case (the rule of from_values_into()).
	// The exact name wins; `p_name` itself when there is no such variable.
	static StringName find_variable(const Object *p_object, const StringName &p_name);
	// One flat row back to a record: `position.x` and `position.y` become `position: {x, y}`; an object of only empty cells is
	// null. The step behind tables_to_values(), also used by NodeRecords.apply() (#838).
	static Dictionary group_columns(const Dictionary &p_row);

private:
	struct Converter {
		Ref<Script> script;
		StringName native;
		Callable to_values;
		Callable from_values;
	};

	mutable RWLock lock;
	HashMap<StringName, Converter> native_converters;
	HashMap<ObjectID, Converter> script_converters;
	Settings project_settings;
	Ref<DataMapperOptions> project_defaults;
	bool project_defaults_valid = false;

	struct Context;
	struct TypeSpec;

	void _settings_changed();
	bool _node_hooks_ready(const Context &p_context) const;
	bool _find_converter(const Ref<Script> &p_script, const StringName &p_native, Converter &r_converter) const;
	bool _find_object_converter(const Object *p_object, Converter &r_converter) const;
	bool _find_spec_converter(const TypeSpec &p_spec, Converter &r_converter) const;
	Error _get_converter_key(const Variant &p_type, Ref<Script> &r_script, StringName &r_native) const;

	Variant _to_plain(const Variant &p_value, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	bool _write_form(const Variant &p_value, const PropertyInfo *p_info, Context &p_context, const String &p_path) const;
	Variant _list_to_plain(const Array &p_source, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	Variant _dictionary_to_plain(const Dictionary &p_source, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	Variant _key_to_plain(const Variant &p_key, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	Variant _simple_to_plain(const Variant &p_value, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	Variant _from_plain(const Variant &p_values, const TypeSpec &p_spec, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	Variant _convert_plain(const Variant &p_values, const TypeSpec &p_spec, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	void _populate(Object *p_object, const Dictionary &p_values, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	bool _object_as_value(Object *p_object, Context &p_context, const String &p_path, Variant &r_plain) const;
	bool _open_variable(const Object *p_object, PropertyInfo &r_info, const Dictionary &p_record, Context &p_context, String &r_path, const Vector<String> &p_selection, String &r_name, Vector<String> &r_child) const;
	Variant _object_to_plain(Object *p_object, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	Variant _object_from_plain(const Variant &p_values, const TypeSpec &p_spec, Context &p_context, const String &p_path, const Vector<String> &p_selection) const;
	Variant _shape(const TypeSpec &p_spec, Context &p_context, HashSet<String> &r_open, const Vector<String> &p_selection, bool p_top) const;
	Dictionary _object_shape(const Object *p_object, Context &p_context, HashSet<String> &r_open, const Vector<String> &p_selection) const;
	Variant _call_converter(const Callable &p_callable, const Variant &p_argument, Context &p_context, const String &p_path) const;
	Ref<DataMapperOptions> _get_options(Context &p_context) const;

	void _init_context(Context &r_context, const Ref<DataMapperOptions> &p_options) const;
	void _finish(Context &p_context, const Variant &p_value, DataResult *r_result) const;
	Ref<DataResult> _run_to_values(const Variant &p_value, const Ref<DataMapperOptions> &p_options, bool *r_needs_copy = nullptr, bool p_keep_bytes = false, bool p_keep_dates = false, ValueForms *p_forms = nullptr) const;
	Ref<DataResult> _run_from_values(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options, ValueForms *p_forms = nullptr, String (*p_open_record)(Dictionary &) = nullptr) const;
	Ref<DataResult> _run_from_values_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options, ValueForms *p_forms = nullptr, String (*p_open_record)(Dictionary &) = nullptr) const;
	bool _open_record(Dictionary &r_fields, Context &p_context, const String &p_path) const;
	bool _resolve_type(const Variant &p_type, TypeSpec &r_spec, Context &p_context) const;
	Variant _result_or_print(const Ref<DataResult> &p_result) const;

protected:
	static void _bind_methods();

public:
	static DataMapper *get_singleton();

	// The Project Settings `data_files/mapping/...`, cached; rebuilt when the settings change.
	Settings get_project_settings() const;

	Variant to_values(const Variant &p_value, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>()) const;
	Ref<DataResult> try_to_values(const Variant &p_value, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>()) const;
	Variant from_values(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>()) const;
	Ref<DataResult> try_from_values(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>()) const;
	Error from_values_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>()) const;
	Ref<DataResult> try_from_values_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>()) const;

	Error register_converter(const Variant &p_type, const Callable &p_to_values, const Callable &p_from_values);
	bool unregister_converter(const Variant &p_type);
	bool has_converter(const Variant &p_type_or_object) const;
	void clear_converters();

	Dictionary values_to_tables(const Variant &p_values, const String &p_table_name, const String &p_key = String()) const;
	// C++ only (#836): with the shape of one record (get_shape()), the columns and inner tables come from the declared type, so
	// an empty list and a null object inside give the same columns as full ones. `r_columns` (may be null) gets the column
	// names of every table, also of a table without rows: table name -> PackedStringArray.
	Dictionary values_to_tables(const Variant &p_values, const String &p_table_name, const String &p_key, const Variant &p_shape, Dictionary *r_columns = nullptr) const;
	Variant tables_to_values(const Dictionary &p_tables, const String &p_table_name, const String &p_key = String()) const;

	// C++ only, for NodeRecords and the flat formats. `r_result` may be null. Failure: null and the error in `r_result`.
	Variant value_to_plain(const Variant &p_value, const PropertyInfo &p_info, const Settings &p_settings, const String &p_path, DataResult *r_result) const;
	Variant plain_to_value(const Variant &p_values, const PropertyInfo &p_info, const Settings &p_settings, const String &p_path, DataResult *r_result) const;
	// C++ only (#836): the shape of a type in a flat format. A record is a Dictionary of its variables (an empty Dictionary: parts
	// not known, like a Dictionary variable), a list of records is an Array holding the record shape, one column is null.
	// `p_type` as in from_values(); a typed Array gives the shape of its records.
	Variant get_shape(const Variant &p_type, const Settings &p_settings) const;
	// C++ only, for a save in the background (#919): `try_to_values()` that also tells whether the values must be copied before
	// another thread uses them. The mapper makes every list and dictionary new, only a converter may return one the game keeps.
	// `p_keep_bytes`, `p_keep_dates` and `p_forms`: see `Settings`.
	Ref<DataResult> to_values_for_save(const Variant &p_value, const Ref<DataMapperOptions> &p_options, bool &r_needs_copy, bool p_keep_bytes = false, bool p_keep_dates = false, ValueForms *p_forms = nullptr) const;
	// C++ only: `try_from_values()` and `try_from_values_into()` with `Settings::forms`.
	Ref<DataResult> try_from_forms(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options, ValueForms &r_forms) const;
	Ref<DataResult> try_from_forms_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options, ValueForms &r_forms) const;
	// C++ only, for a load: `try_from_values()` and `try_from_values_into()` with `Settings::open_record`.
	Ref<DataResult> from_values_for_load(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options, String (*p_open_record)(Dictionary &)) const;
	Ref<DataResult> from_values_for_load_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options, String (*p_open_record)(Dictionary &)) const;
	// C++ only, for DataLayout (#919): a new object of the type with its default values. A converter of the class is not called:
	// it reads the values of a file, and here are none.
	Ref<DataResult> try_make_object(const Variant &p_type) const;
	// The same from an object that is there: nothing of its class is made. Null for a converter, which decides its own values.
	Variant get_object_shape(const Object *p_object, const Settings &p_settings) const;
	// The type of a column that holds simple values of `p_type` (`Settings::table`): bool, int, float, String or
	// PackedByteArray; NIL if only the values tell it.
	static Variant::Type get_table_type(Variant::Type p_type);

	DataMapper();
	~DataMapper();
};
