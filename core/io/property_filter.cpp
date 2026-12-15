/**************************************************************************/
/*  property_filter.cpp                                                   */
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

#include "property_filter.h"

#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"

bool PropertyFilter::get_declared_properties(const String &p_class, LocalVector<String> &r_names) {
	const StringName class_name = p_class;
	const uint32_t skipped = PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_GROUP | PROPERTY_USAGE_SUBGROUP | PROPERTY_USAGE_INTERNAL;
	if (ClassDB::class_exists(class_name)) {
		List<PropertyInfo> list;
		ClassDB::get_property_list(class_name, &list, true);
		for (const PropertyInfo &info : list) {
			if ((info.usage & PROPERTY_USAGE_STORAGE) && !(info.usage & skipped)) {
				r_names.push_back(info.name);
			}
		}
		return true;
	}
	if (!ScriptServer::is_global_class(class_name)) {
		return false;
	}
	const Ref<Script> script = ResourceLoader::load(ScriptServer::get_global_class_path(class_name), "Script");
	if (script.is_null()) {
		return false;
	}
	// A script lists the members of its base scripts too: only the ones the base does not have are its own.
	HashSet<String> inherited;
	const Ref<Script> base = script->get_base_script();
	if (base.is_valid()) {
		List<PropertyInfo> base_list;
		base->get_script_property_list(&base_list);
		for (const PropertyInfo &info : base_list) {
			inherited.insert(info.name);
		}
	}
	List<PropertyInfo> list;
	script->get_script_property_list(&list);
	for (const PropertyInfo &info : list) {
		if ((info.usage & PROPERTY_USAGE_STORAGE) && !(info.usage & skipped) && !inherited.has(info.name)) {
			r_names.push_back(info.name);
		}
	}
	return true;
}

void PropertyFilter::split_entry(const String &p_entry, String &r_prefix, String &r_value) {
	r_prefix = "p";
	r_value = p_entry.strip_edges();
	if (r_value.length() >= 2 && r_value[1] == ':' && (r_value[0] == 'p' || r_value[0] == 'c' || r_value[0] == 't')) {
		r_prefix = r_value.substr(0, 1);
		r_value = r_value.substr(2).strip_edges();
	}
}

bool PropertyFilter::is_entry_valid(const String &p_entry, const HashSet<String> &p_stored) {
	String prefix, value;
	split_entry(p_entry, prefix, value);
	if (value.is_empty()) {
		return false;
	}
	if (prefix == "p") {
		return p_stored.has(value.get_slicec('.', 0));
	}
	if (prefix == "c") {
		LocalVector<String> names;
		return get_declared_properties(value, names);
	}
	const Variant::Type type = Variant::get_type_by_name(value);
	return type != Variant::VARIANT_MAX && type != Variant::NIL;
}

bool PropertyFilter::select(const LocalVector<Property> &p_available, const PackedStringArray &p_filter, SerializerOptions::FilterRule p_mode, LocalVector<String> &r_columns, HashSet<String> &r_excluded) {
	r_columns.clear();
	r_excluded.clear();
	if (p_filter.is_empty()) {
		return false;
	}
	// An entry matches in any name case (`ItemName` is the column `item_name`); the exact name wins.
	HashMap<String, String> available;
	for (const Property &property : p_available) {
		available.insert(property.name, property.name);
	}
	for (const Property &property : p_available) {
		const String snake = property.name.to_snake_case();
		if (!available.has(snake)) {
			available.insert(snake, property.name);
		}
	}
	const auto find = [&available](const String &p_name) {
		const String *found = available.getptr(p_name);
		return found != nullptr ? found : available.getptr(p_name.to_snake_case());
	};
	LocalVector<String> matches; // In filter order, with duplicates.
	for (const String &entry : p_filter) {
		String prefix, value;
		split_entry(entry, prefix, value);
		if (value.is_empty()) {
			WARN_PRINT(vformat("The property filter entry \"%s\" is empty.", entry));
			continue;
		}
		if (prefix == "p") {
			const String root = value.get_slicec('.', 0);
			const String *found = find(root);
			if (found != nullptr) {
				matches.push_back(*found + value.substr(root.length()));
			} else {
				WARN_PRINT(vformat("The property filter entry \"%s\": there is no stored property \"%s\".", entry, root));
			}
		} else if (prefix == "c") {
			LocalVector<String> declared;
			if (!get_declared_properties(value, declared)) {
				WARN_PRINT(vformat("The property filter entry \"%s\": there is no class \"%s\".", entry, value));
				continue;
			}
			for (const String &name : declared) {
				const String *found = find(name);
				if (found != nullptr) {
					matches.push_back(*found);
				}
			}
		} else {
			const Variant::Type type = Variant::get_type_by_name(value);
			if (type == Variant::VARIANT_MAX || type == Variant::NIL) {
				WARN_PRINT(vformat("The property filter entry \"%s\": \"%s\" is no Variant type.", entry, value));
				continue;
			}
			for (const Property &property : p_available) {
				if (property.type == type) {
					matches.push_back(property.name);
				}
			}
		}
	}
	if (p_mode == SerializerOptions::FILTER_INCLUDE_ONLY) {
		HashSet<String> seen;
		for (const String &match : matches) {
			if (!seen.has(match)) {
				seen.insert(match);
				r_columns.push_back(match);
			}
		}
		return true;
	}
	for (const String &match : matches) {
		r_excluded.insert(match);
	}
	for (const Property &property : p_available) {
		if (!r_excluded.has(property.name)) {
			r_columns.push_back(property.name);
		}
	}
	return true;
}
