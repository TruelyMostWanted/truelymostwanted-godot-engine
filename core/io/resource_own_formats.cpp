/**************************************************************************/
/*  resource_own_formats.cpp                                              */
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

#include "resource_own_formats.h"

#include "core/object/class_db.h"

HashMap<StringName, ResourceOwnFormats::Entry> &ResourceOwnFormats::_get_classes() {
	static HashMap<StringName, Entry> classes;
	return classes;
}

const ResourceOwnFormats::Entry *ResourceOwnFormats::_find(const Ref<Resource> &p_resource) {
	if (p_resource.is_null()) {
		return nullptr;
	}
	const StringName class_name = p_resource->get_class_name();
	for (const KeyValue<StringName, Entry> &E : _get_classes()) {
		if (ClassDB::is_parent_class(class_name, E.key)) {
			return &E.value;
		}
	}
	return nullptr;
}

void ResourceOwnFormats::add_class(const StringName &p_class, Scope p_scope, bool p_creatable) {
	Entry entry;
	entry.scope = p_scope;
	entry.creatable = p_creatable;
	_get_classes()[p_class] = entry;
}

void ResourceOwnFormats::remove_class(const StringName &p_class) {
	_get_classes().erase(p_class);
}

bool ResourceOwnFormats::is_refused_by_generic_savers(const Ref<Resource> &p_resource) {
	const Entry *entry = _find(p_resource);
	return entry && entry->scope == SCOPE_EVERYWHERE;
}

void ResourceOwnFormats::filter_dialog_extensions(const Ref<Resource> &p_resource, List<String> *r_extensions) {
	ERR_FAIL_NULL(r_extensions);
	HashSet<String> listed;
	for (List<String>::Element *E = r_extensions->front(); E;) {
		List<String>::Element *next = E->next();
		// Two savers can write one format (.png, .webp), and .fontdata is what the font importer writes.
		if (E->get() == "fontdata" || listed.has(E->get())) {
			r_extensions->erase(E);
		} else {
			listed.insert(E->get());
		}
		E = next;
	}
	if (!_find(p_resource)) {
		return;
	}
	const String base = p_resource->get_base_extension().to_lower();
	for (List<String>::Element *E = r_extensions->front(); E;) {
		List<String>::Element *next = E->next();
		const String extension = E->get().to_lower();
		if (extension == "tres" || extension == "res" || extension == base) {
			r_extensions->erase(E);
		}
		E = next;
	}
}

void ResourceOwnFormats::get_uncreatable_classes(HashSet<StringName> *r_classes) {
	ERR_FAIL_NULL(r_classes);
	for (const KeyValue<StringName, Entry> &E : _get_classes()) {
		if (!E.value.creatable) {
			r_classes->insert(E.key);
		}
	}
}
