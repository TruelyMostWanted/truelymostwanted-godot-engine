/**************************************************************************/
/*  ref_texture_rect.cpp                                                  */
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

#include "ref_texture_rect.h"

#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "scene/property_utils.h"

// False only for a type that is known and never a texture, such as a scene or a script: those are not even loaded.
// The type is empty when no loader names it, also for a `.tres` that the export converted.
static bool can_be_texture(const StringName &p_type) {
	const StringName &texture_type = Texture2D::get_class_static();
	return !ClassDB::class_exists(p_type) || ClassDB::is_parent_class(p_type, texture_type) || ClassDB::is_parent_class(texture_type, p_type);
}

void RefTextureRect::set_texture_path(const String &p_value) {
	if (p_value == get_texture_path()) {
		return; // The inspector sends an unchanged empty field too: a texture without a path has to stay.
	}
	if (p_value.is_empty()) {
		set_texture(Ref<Texture2D>());
		return;
	}

	// Without a loader for the file, only the error below is printed. No type hint: loaders of own file endings often name no type, so the cast decides.
	Ref<Texture2D> loaded;
	if (ResourceLoader::exists(p_value) && can_be_texture(ResourceLoader::get_resource_type(p_value))) {
		loaded = ResourceLoader::load(p_value);
	}
	set_texture(loaded);
	ERR_FAIL_COND_MSG(loaded.is_null(), vformat("Cannot set texture_path: \"%s\" does not exist or is not a Texture2D.", p_value));
}

String RefTextureRect::get_texture_path() const {
	const Ref<Texture2D> current = get_texture();
	return current.is_valid() ? current->get_path() : String();
}

// Undo in the inspector sets these back too: it also brings back a texture without a path.
// `ADD_LINKED_PROPERTY` only links properties of one class, and `texture` belongs to TextureRect.
PackedStringArray RefTextureRect::_get_linked_undo_properties(const String &p_property, const Variant &p_new_value) const {
	PackedStringArray properties;
	if (p_property == "texture_path") {
		properties.push_back("texture");
	}
	return properties;
}

bool RefTextureRect::_property_can_revert(const StringName &p_name) const {
	return p_name == "texture_path";
}

bool RefTextureRect::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	if (p_name != "texture_path") {
		return false;
	}
	// The path is never saved, so the saved `texture` of an instanced scene tells the value to go back to.
	const Ref<Texture2D> saved = PropertyUtils::get_property_default_value(this, "texture");
	r_property = saved.is_valid() ? saved->get_path() : String();
	return true;
}

void RefTextureRect::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_texture_path", "value"), &RefTextureRect::set_texture_path);
	ClassDB::bind_method(D_METHOD("get_texture_path"), &RefTextureRect::get_texture_path);
	ClassDB::bind_method(D_METHOD("_get_linked_undo_properties", "for_property", "for_value"), &RefTextureRect::_get_linked_undo_properties);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "texture_path", PROPERTY_HINT_FILE_PATH, "*.png,*.jpg,*.jpeg,*.webp,*.svg,*.bmp,*.tga,*.exr,*.hdr,*.dds,*.ktx,*.ktx2,*.tres,*.res", PROPERTY_USAGE_EDITOR), "set_texture_path", "get_texture_path");
}
