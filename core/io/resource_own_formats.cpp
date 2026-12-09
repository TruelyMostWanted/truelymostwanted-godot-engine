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

HashMap<StringName, bool> &ResourceOwnFormats::_get_classes() {
	static HashMap<StringName, bool> classes;
	return classes;
}

void ResourceOwnFormats::add_class(const StringName &p_class, bool p_import_extension) {
	_get_classes()[p_class] = p_import_extension;
}

void ResourceOwnFormats::remove_class(const StringName &p_class) {
	_get_classes().erase(p_class);
}

bool ResourceOwnFormats::has(const Ref<Resource> &p_resource) {
	if (p_resource.is_null()) {
		return false;
	}
	for (const KeyValue<StringName, bool> &E : _get_classes()) {
		if (p_resource->is_class(E.key)) {
			return true;
		}
	}
	return false;
}

bool ResourceOwnFormats::has_import_extension(const Ref<Resource> &p_resource) {
	if (p_resource.is_null()) {
		return false;
	}
	for (const KeyValue<StringName, bool> &E : _get_classes()) {
		if (E.value && p_resource->is_class(E.key)) {
			return true;
		}
	}
	return false;
}
