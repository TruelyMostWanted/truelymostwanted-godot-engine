/**************************************************************************/
/*  command.cpp                                                           */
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

#include "command.h"

#include "core/io/data_layout.h"
#include "core/io/number_text.h"
#include "core/object/class_db.h"

String Command::kind_name(CommandKind p_kind) {
	switch (p_kind) {
		case KIND_CHAT:
			return "CHAT";
		case KIND_GAMEPLAY:
			return "GAMEPLAY";
		case KIND_DEBUG:
			return "DEBUG";
		case KIND_API:
			return "API";
		case KIND_CHEAT:
			return "CHEAT";
	}
	return itos(p_kind);
}

void Command::get_enum_items(const DataLayoutColumn *p_column, PackedStringArray &r_names, Vector<int64_t> &r_values) {
	r_names.clear();
	r_values.clear();
	if (!p_column || p_column->get_effective_kind() != DataLayoutColumn::KIND_ENUM) {
		return;
	}
	int64_t next = 0;
	for (const String &item : p_column->get_enum_names()) {
		const int colon = item.rfind_char(':');
		String item_name = item.strip_edges();
		if (colon != -1 && item.substr(colon + 1).strip_edges().is_valid_int()) {
			item_name = item.substr(0, colon).strip_edges();
			next = NumberText::to_int(item.substr(colon + 1).strip_edges());
		}
		r_names.push_back(item_name);
		r_values.push_back(next);
		next = int64_t(uint64_t(next) + 1); // Wraps instead of overflowing (#721).
	}
}

int Command::find_enum_item(const PackedStringArray &p_names, const String &p_text) {
	bool has_number = false;
	for (int i = 0; i < p_names.size(); i++) {
		if (p_names[i].nocasecmp_to(p_text) == 0) {
			return i;
		}
		has_number = has_number || p_names[i].is_valid_int();
	}
	int found = -1;
	for (int i = 0; has_number && i < p_names.size(); i++) {
		// The longest name wins: `level_armor_2` is `armor_2`, not `2`.
		if (p_text.to_lower().ends_with("_" + p_names[i].to_lower()) && (found < 0 || p_names[i].length() > p_names[found].length())) {
			found = i;
		}
	}
	return found;
}

void Command::set_domain(const String &p_domain) {
	domain = p_domain.strip_edges();
	emit_changed();
}

void Command::set_command_name(const String &p_name) {
	name_words = p_name.split(" ", false);
	command_name = String(" ").join(name_words);
	emit_changed();
}

void Command::set_subcommand(const String &p_subcommand) {
	subcommand = p_subcommand.strip_edges();
	emit_changed();
}

void Command::set_kind(CommandKind p_kind) {
	kind = p_kind;
	emit_changed();
}

void Command::set_flags(BitField<CommandFlag> p_flags) {
	flags = p_flags;
	emit_changed();
}

void Command::set_call_name(const StringName &p_call_name) {
	call_name = p_call_name;
	emit_changed();
}

void Command::set_parameters(const Ref<DataLayout> &p_parameters) {
	parameters = p_parameters;
	emit_changed();
}

void Command::set_default_values(const Array &p_values) {
	default_values = p_values;
	emit_changed();
}

int Command::get_first_optional() const {
	const int count = parameters.is_valid() ? parameters->get_columns().size() : 0;
	return MAX(0, count - default_values.size());
}

void Command::set_description(const String &p_description) {
	description = p_description;
	emit_changed();
}

String Command::get_full_name() const {
	String path = domain;
	if (!command_name.is_empty()) {
		path += " " + command_name;
	}
	if (!subcommand.is_empty()) {
		path += " " + subcommand;
	}
	return path;
}

int Command::get_enum_column() const {
	if (parameters.is_null()) {
		return -1;
	}
	const TypedArray<DataLayoutColumn> columns = parameters->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_valid() && column->get_effective_kind() == DataLayoutColumn::KIND_ENUM) {
			return i;
		}
	}
	return -1;
}

String Command::get_usage() const {
	String usage = "/" + get_full_name();
	if (parameters.is_null()) {
		return usage;
	}
	const TypedArray<DataLayoutColumn> columns = parameters->get_columns();
	const int first_optional = get_first_optional();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_null()) {
			continue;
		}
		PackedStringArray names;
		Vector<int64_t> values;
		get_enum_items(column.ptr(), names, values);
		String text = String(column->get_name()) + ": " + (names.is_empty() ? Variant::get_type_name(column->get_value_type()) : String("|").join(names));
		if (i < first_optional) {
			usage += " <" + text + ">";
		} else {
			const Variant &default_value = default_values[i - first_optional];
			if (default_value.get_type() != Variant::NIL) {
				text += " = " + String(default_value);
			}
			usage += " [" + text + "]";
		}
	}
	return usage;
}

void Command::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_domain", "domain"), &Command::set_domain);
	ClassDB::bind_method(D_METHOD("get_domain"), &Command::get_domain);
	ClassDB::bind_method(D_METHOD("set_command_name", "name"), &Command::set_command_name);
	ClassDB::bind_method(D_METHOD("get_command_name"), &Command::get_command_name);
	ClassDB::bind_method(D_METHOD("set_subcommand", "subcommand"), &Command::set_subcommand);
	ClassDB::bind_method(D_METHOD("get_subcommand"), &Command::get_subcommand);
	ClassDB::bind_method(D_METHOD("set_kind", "kind"), &Command::set_kind);
	ClassDB::bind_method(D_METHOD("get_kind"), &Command::get_kind);
	ClassDB::bind_method(D_METHOD("set_flags", "flags"), &Command::set_flags);
	ClassDB::bind_method(D_METHOD("get_flags"), &Command::get_flags);
	ClassDB::bind_method(D_METHOD("set_call_name", "call_name"), &Command::set_call_name);
	ClassDB::bind_method(D_METHOD("get_call_name"), &Command::get_call_name);
	ClassDB::bind_method(D_METHOD("set_parameters", "parameters"), &Command::set_parameters);
	ClassDB::bind_method(D_METHOD("get_parameters"), &Command::get_parameters);
	ClassDB::bind_method(D_METHOD("set_default_values", "default_values"), &Command::set_default_values);
	ClassDB::bind_method(D_METHOD("get_default_values"), &Command::get_default_values);
	ClassDB::bind_method(D_METHOD("set_description", "description"), &Command::set_description);
	ClassDB::bind_method(D_METHOD("get_description"), &Command::get_description);
	ClassDB::bind_method(D_METHOD("get_full_name"), &Command::get_full_name);
	ClassDB::bind_method(D_METHOD("get_usage"), &Command::get_usage);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "domain"), "set_domain", "get_domain");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name"), "set_command_name", "get_command_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "subcommand"), "set_subcommand", "get_subcommand");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "Chat:1,Gameplay:2,Debug:4,API:8,Cheat:16"), "set_kind", "get_kind");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "flags", PROPERTY_HINT_FLAGS, "Hidden,Short Values"), "set_flags", "get_flags");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "call_name"), "set_call_name", "get_call_name");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "parameters", PROPERTY_HINT_RESOURCE_TYPE, DataLayout::get_class_static()), "set_parameters", "get_parameters");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "default_values"), "set_default_values", "get_default_values");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "description", PROPERTY_HINT_MULTILINE_TEXT), "set_description", "get_description");

	BIND_BITFIELD_FLAG(KIND_CHAT);
	BIND_BITFIELD_FLAG(KIND_GAMEPLAY);
	BIND_BITFIELD_FLAG(KIND_DEBUG);
	BIND_BITFIELD_FLAG(KIND_API);
	BIND_BITFIELD_FLAG(KIND_CHEAT);

	BIND_BITFIELD_FLAG(FLAG_HIDDEN);
	BIND_BITFIELD_FLAG(FLAG_SHORT_VALUES);
}

void Commands::set_entries(const TypedArray<Command> &p_entries) {
	entries = p_entries;
	emit_changed();
}

void Commands::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_entries", "entries"), &Commands::set_entries);
	ClassDB::bind_method(D_METHOD("get_entries"), &Commands::get_entries);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "entries", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("Command")), "set_entries", "get_entries");
}
