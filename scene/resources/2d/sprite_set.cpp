/**************************************************************************/
/*  sprite_set.cpp                                                        */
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

#include "sprite_set.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

void SpriteSet::_touch(int32_t p_id) {
	version++;
	entry_versions[p_id] = version;
}

LocalVector<int32_t> SpriteSet::_find_ids(ObjectID p_entry) const {
	LocalVector<int32_t> ids;
	for (const KeyValue<int32_t, Ref<SpriteSetEntry>> &kv : entries) {
		if (kv.value->get_instance_id() == p_entry) {
			ids.push_back(kv.key);
		}
	}
	return ids;
}

void SpriteSet::_entry_changed(ObjectID p_entry) {
	for (const int32_t id : _find_ids(p_entry)) {
		_touch(id);
		emit_changed();
	}
}

void SpriteSet::_attach(int32_t p_id, const Ref<SpriteSetEntry> &p_entry) {
	entries.insert(p_id, p_entry);
	// An entry can stand under two numbers, but is connected once: a signal does not tell apart what is bound.
	p_entry->connect_changed(callable_mp(this, &SpriteSet::_entry_changed).bind(p_entry->get_instance_id()));
	_raise_next_id((int64_t)p_id + 1);
	_touch(p_id);
}

void SpriteSet::_detach(int32_t p_id) {
	const Ref<SpriteSetEntry> entry = entries[p_id];
	entries.erase(p_id);
	if (_find_ids(entry->get_instance_id()).is_empty()) {
		entry->disconnect_changed(callable_mp(this, &SpriteSet::_entry_changed).bind(entry->get_instance_id()));
	}
	_touch(p_id);
}

void SpriteSet::_raise_next_id(int64_t p_next_id) {
	next_id = (int32_t)CLAMP(p_next_id, (int64_t)next_id, (int64_t)INT32_MAX);
}

bool SpriteSet::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name == SNAME("next_id")) {
		_raise_next_id(p_value);
		return true;
	}
	return false;
}

bool SpriteSet::_get(const StringName &p_name, Variant &r_ret) const {
	if (p_name == SNAME("next_id")) {
		r_ret = next_id;
		return true;
	}
	return false;
}

void SpriteSet::_get_property_list(List<PropertyInfo> *p_list) const {
	p_list->push_back(PropertyInfo(Variant::INT, "next_id", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE));
}

void SpriteSet::set_entries(const TypedDictionary<int, SpriteSetEntry> &p_value) {
	// Everything is checked first: a wrong entry changes nothing.
	HashMap<int32_t, Ref<SpriteSetEntry>> new_entries;
	for (const KeyValue<Variant, Variant> &kv : p_value) {
		const int64_t id = kv.key;
		const Ref<SpriteSetEntry> entry = kv.value;
		ERR_FAIL_COND_MSG(id < 0 || id >= INT32_MAX, vformat("The number of a SpriteSet entry must be from 0 to %d, but it is %d.", INT32_MAX - 1, id));
		ERR_FAIL_COND_MSG(entry.is_null(), vformat("The entry %d of the SpriteSet is empty.", id));
		new_entries.insert((int32_t)id, entry);
	}

	bool changed = false;
	for (const int32_t id : get_entry_ids()) {
		const HashMap<int32_t, Ref<SpriteSetEntry>>::ConstIterator E = new_entries.find(id);
		if (!E || E->value != entries[id]) {
			_detach(id);
			changed = true;
		}
	}
	for (const KeyValue<int32_t, Ref<SpriteSetEntry>> &kv : new_entries) {
		if (!entries.has(kv.key)) {
			_attach(kv.key, kv.value);
			changed = true;
		}
	}
	if (changed) {
		emit_changed();
	}
}

TypedDictionary<int, SpriteSetEntry> SpriteSet::get_entries() const {
	TypedDictionary<int, SpriteSetEntry> ret;
	for (const int32_t id : get_entry_ids()) {
		ret[id] = entries[id];
	}
	return ret;
}

int SpriteSet::add_entry(const Ref<SpriteSetEntry> &p_entry, int p_id) {
	ERR_FAIL_COND_V_MSG(p_entry.is_null(), -1, "Cannot add an empty entry to a SpriteSet.");
	ERR_FAIL_COND_V_MSG(p_id < -1, -1, vformat("The number of a SpriteSet entry must not be negative, but it is %d.", p_id));
	const int32_t id = p_id == -1 ? next_id : p_id;
	ERR_FAIL_COND_V_MSG(id == INT32_MAX, -1, "The SpriteSet has no number left for another entry.");
	ERR_FAIL_COND_V_MSG(entries.has(id), -1, vformat("The number %d is already taken in the SpriteSet.", id));

	_attach(id, p_entry);
	emit_changed();
	return id;
}

void SpriteSet::remove_entry(int p_id) {
	ERR_FAIL_COND_MSG(!entries.has(p_id), vformat("The SpriteSet has no entry %d.", p_id));
	_detach(p_id);
	emit_changed();
}

Ref<SpriteSetEntry> SpriteSet::get_entry(int p_id) const {
	const HashMap<int32_t, Ref<SpriteSetEntry>>::ConstIterator E = entries.find(p_id);
	return E ? E->value : Ref<SpriteSetEntry>();
}

bool SpriteSet::has_entry(int p_id) const {
	return entries.has(p_id);
}

int SpriteSet::find_entry(const String &p_name) const {
	int found = -1;
	for (const KeyValue<int32_t, Ref<SpriteSetEntry>> &kv : entries) {
		if ((found == -1 || kv.key < found) && kv.value->get_name() == p_name) {
			found = kv.key;
		}
	}
	return found;
}

PackedInt32Array SpriteSet::get_entry_ids() const {
	PackedInt32Array ids;
	ids.reserve(entries.size());
	for (const KeyValue<int32_t, Ref<SpriteSetEntry>> &kv : entries) {
		ids.push_back(kv.key);
	}
	ids.sort();
	return ids;
}

LocalVector<int32_t> SpriteSet::get_entries_changed_since(uint64_t p_version) const {
	LocalVector<int32_t> ids;
	for (const KeyValue<int32_t, uint64_t> &kv : entry_versions) {
		if (kv.value > p_version) {
			ids.push_back(kv.key);
		}
	}
	return ids;
}

void SpriteSet::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_entries", "value"), &SpriteSet::set_entries);
	ClassDB::bind_method(D_METHOD("get_entries"), &SpriteSet::get_entries);
	ClassDB::bind_method(D_METHOD("add_entry", "entry", "id"), &SpriteSet::add_entry, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("remove_entry", "id"), &SpriteSet::remove_entry);
	ClassDB::bind_method(D_METHOD("get_entry", "id"), &SpriteSet::get_entry);
	ClassDB::bind_method(D_METHOD("has_entry", "id"), &SpriteSet::has_entry);
	ClassDB::bind_method(D_METHOD("find_entry", "name"), &SpriteSet::find_entry);
	ClassDB::bind_method(D_METHOD("get_entry_ids"), &SpriteSet::get_entry_ids);

	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "entries", PROPERTY_HINT_DICTIONARY_TYPE, "int;SpriteSetEntry"), "set_entries", "get_entries");
}
