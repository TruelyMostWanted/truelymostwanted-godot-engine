/**************************************************************************/
/*  sprite_set.h                                                          */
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

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_dictionary.h"
#include "scene/resources/2d/sprite_set_entry.h"

// The list of what a SpriteLayer can draw. Every entry has a fixed number that is never given to another one.
class SpriteSet : public Resource {
	GDCLASS(SpriteSet, Resource);

	HashMap<int32_t, Ref<SpriteSetEntry>> entries;
	int32_t next_id = 0; // Only grows, saved in the file.

	// When each entry changed the last time, removed ones too, so a layer refills only the sprites of these entries.
	HashMap<int32_t, uint64_t> entry_versions;
	uint64_t version = 0;

	void _touch(int32_t p_id);
	LocalVector<int32_t> _find_ids(ObjectID p_entry) const;
	void _entry_changed(ObjectID p_entry);
	void _attach(int32_t p_id, const Ref<SpriteSetEntry> &p_entry);
	void _detach(int32_t p_id);
	void _raise_next_id(int64_t p_next_id);

protected:
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;

public:
	void set_entries(const TypedDictionary<int, SpriteSetEntry> &p_value);
	TypedDictionary<int, SpriteSetEntry> get_entries() const;

	int add_entry(const Ref<SpriteSetEntry> &p_entry, int p_id = -1);
	void remove_entry(int p_id);
	Ref<SpriteSetEntry> get_entry(int p_id) const;
	bool has_entry(int p_id) const;
	int find_entry(const String &p_name) const;
	PackedInt32Array get_entry_ids() const;

	// For the layers: a number that grows with every change, and the entries that changed after it was `p_version`.
	uint64_t get_version() const { return version; }
	LocalVector<int32_t> get_entries_changed_since(uint64_t p_version) const;
};
