/**************************************************************************/
/*  property_selection.cpp                                                */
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

#include "property_selection.h"

#include "core/object/class_db.h"

void PropertySelection::set_properties(const PackedStringArray &p_properties) {
	properties = p_properties;
	emit_changed();
}

PackedStringArray PropertySelection::get_properties() const {
	return properties;
}

void PropertySelection::set_classes(const PackedStringArray &p_classes) {
	classes = p_classes;
	emit_changed();
}

PackedStringArray PropertySelection::get_classes() const {
	return classes;
}

bool PropertySelection::is_empty() const {
	return properties.is_empty() && classes.is_empty();
}

void PropertySelection::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_properties", "properties"), &PropertySelection::set_properties);
	ClassDB::bind_method(D_METHOD("get_properties"), &PropertySelection::get_properties);
	ClassDB::bind_method(D_METHOD("set_classes", "classes"), &PropertySelection::set_classes);
	ClassDB::bind_method(D_METHOD("get_classes"), &PropertySelection::get_classes);
	ClassDB::bind_method(D_METHOD("is_empty"), &PropertySelection::is_empty);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "properties"), "set_properties", "get_properties");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "classes"), "set_classes", "get_classes");
}
