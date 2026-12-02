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

#include "core/object/class_db.h"

String Command::type_name(Variant::Type p_type) {
	return p_type == Variant::NIL ? String("String") : Variant::get_type_name(p_type);
}

Array Command::get_parameters() const {
	Array result;
	for (const Parameter &parameter : parameters) {
		Dictionary entry;
		entry["name"] = parameter.name;
		entry["type"] = parameter.type;
		if (parameter.has_default) {
			entry["default"] = parameter.default_value;
		}
		entry["hint"] = parameter.hint;
		result.push_back(entry);
	}
	return result;
}

String Command::get_usage() const {
	String usage = name;
	if (untyped) {
		if (untyped_count < 0) {
			return usage + " ...";
		}
		for (int i = 0; i < untyped_count; i++) {
			usage += vformat(" <arg%d: String>", i + 1);
		}
		return usage;
	}
	for (const Parameter &parameter : parameters) {
		const String text = parameter.name + ": " + type_name(parameter.type);
		usage += parameter.has_default ? vformat(" [%s = %s]", text, parameter.default_value.get_construct_string()) : vformat(" <%s>", text);
	}
	return usage;
}

void Command::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_name"), &Command::get_name);
	ClassDB::bind_method(D_METHOD("get_callable"), &Command::get_callable);
	ClassDB::bind_method(D_METHOD("get_description"), &Command::get_description);
	ClassDB::bind_method(D_METHOD("get_flags"), &Command::get_flags);
	ClassDB::bind_method(D_METHOD("get_parameters"), &Command::get_parameters);
	ClassDB::bind_method(D_METHOD("get_usage"), &Command::get_usage);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name"), "", "get_name");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "callable"), "", "get_callable");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "description"), "", "get_description");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "flags", PROPERTY_HINT_FLAGS, "Cheat:1,Hidden:2"), "", "get_flags");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "parameters"), "", "get_parameters");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "usage"), "", "get_usage");

	BIND_BITFIELD_FLAG(COMMAND_CHEAT);
	BIND_BITFIELD_FLAG(COMMAND_HIDDEN);
}
