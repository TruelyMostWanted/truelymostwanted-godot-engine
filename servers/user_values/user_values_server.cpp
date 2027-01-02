/**************************************************************************/
/*  user_values_server.cpp                                                */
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

#include "user_values_server.h"

#include "core/config/project_settings.h"
#include "core/debugger/engine_debugger.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/thread.h"

UserValuesServer *UserValuesServer::singleton = nullptr;

#define USER_VALUES_MAIN_THREAD_V(m_retval) \
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), m_retval, "UserValuesServer: call it on the main thread only.")

#define USER_VALUES_MAIN_THREAD() \
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "UserValuesServer: call it on the main thread only.")

bool UserValuesServer::_is_storable(const Variant &p_value, int p_depth) {
	if (p_depth > Variant::MAX_RECURSION_DEPTH) {
		return false;
	}
	switch (p_value.get_type()) {
		case Variant::OBJECT:
		case Variant::RID:
		case Variant::CALLABLE:
		case Variant::SIGNAL: {
			return false;
		}
		case Variant::ARRAY: {
			const Array array = p_value;
			if (array.get_typed_builtin() == Variant::OBJECT) {
				return false;
			}
			for (const Variant &element : array) {
				if (!_is_storable(element, p_depth + 1)) {
					return false;
				}
			}
			return true;
		}
		case Variant::DICTIONARY: {
			const Dictionary dictionary = p_value;
			if (dictionary.get_typed_key_builtin() == Variant::OBJECT || dictionary.get_typed_value_builtin() == Variant::OBJECT) {
				return false;
			}
			for (const KeyValue<Variant, Variant> &kv : dictionary) {
				if (!_is_storable(kv.key, p_depth + 1)) {
					return false;
				}
				if (!_is_storable(kv.value, p_depth + 1)) {
					return false;
				}
			}
			return true;
		}
		default: {
			return true;
		}
	}
}

bool UserValuesServer::_is_same_value(const Variant &p_a, const Variant &p_b, int p_depth) {
	if (p_depth > Variant::MAX_RECURSION_DEPTH || p_a.get_type() != p_b.get_type()) {
		return false;
	}
	// Variant's == ignores the element types of containers and compares 1 and 1.0 as equal: both are changes here.
	switch (p_a.get_type()) {
		case Variant::ARRAY: {
			const Array a = p_a;
			const Array b = p_b;
			if (a.get_typed_builtin() != b.get_typed_builtin() || a.get_typed_class_name() != b.get_typed_class_name() || a.size() != b.size()) {
				return false;
			}
			for (int i = 0; i < a.size(); i++) {
				if (!_is_same_value(a[i], b[i], p_depth + 1)) {
					return false;
				}
			}
			return true;
		}
		case Variant::DICTIONARY: {
			const Dictionary a = p_a;
			const Dictionary b = p_b;
			if (a.get_typed_key_builtin() != b.get_typed_key_builtin() || a.get_typed_value_builtin() != b.get_typed_value_builtin() || a.get_typed_key_class_name() != b.get_typed_key_class_name() || a.get_typed_value_class_name() != b.get_typed_value_class_name() || a.size() != b.size()) {
				return false;
			}
			for (const KeyValue<Variant, Variant> &kv : a) {
				const Variant *other = b.getptr(kv.key);
				if (!other || !_is_same_value(kv.value, *other, p_depth + 1)) {
					return false;
				}
			}
			return true;
		}
		default: {
			return p_a == p_b;
		}
	}
}

int UserValuesServer::_get_encoded_size(const Variant &p_value) {
	int length = 0;
	const Error error = encode_variant(p_value, nullptr, length, false);
	return error == OK ? length : -1;
}

int64_t UserValuesServer::_get_max_size() const {
	int64_t max_size_kb = DEFAULT_MAX_SIZE_KB;
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings && settings->has_setting(SETTING_MAX_SIZE_KB)) {
		max_size_kb = settings->get_setting(SETTING_MAX_SIZE_KB);
	}
	return MAX(int64_t(1), max_size_kb) * 1024;
}

String UserValuesServer::_get_encryption_key() const {
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (!settings || !settings->has_setting(SETTING_ENCRYPTION_KEY)) {
		return String();
	}
	return settings->get_setting(SETTING_ENCRYPTION_KEY);
}

bool UserValuesServer::_is_allowed_unencrypted(const String &p_path) const {
	if (_get_encryption_key().is_empty()) {
		return false;
	}
	bool allowed = DEFAULT_ALLOW_UNENCRYPTED_FILE;
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings && settings->has_setting(SETTING_ALLOW_UNENCRYPTED_FILE)) {
		allowed = settings->get_setting_with_override(SETTING_ALLOW_UNENCRYPTED_FILE);
	}
	if (!allowed) {
		return false;
	}
	// An encrypted file starts with the magic of FileAccessEncrypted instead.
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	return file.is_valid() && file->get_32() == FILE_MAGIC;
}

Dictionary UserValuesServer::_to_dictionary() const {
	Dictionary dictionary;
	for (const KeyValue<String, Entry> &kv : entries) {
		dictionary[kv.key] = kv.value.value;
	}
	return dictionary;
}

void UserValuesServer::_ensure_loaded() {
	if (!loaded) {
		_load_file();
	}
}

void UserValuesServer::_mark_changed() {
	dirty = true;
	save_failed = false;
	debugger_dirty = true;
}

void UserValuesServer::_send_to_debugger() {
	debugger_dirty = false;
#ifdef DEBUG_ENABLED
	if (EngineDebugger::is_active()) {
		Array data;
		data.push_back(_to_dictionary());
		EngineDebugger::get_singleton()->send_message(DEBUGGER_MESSAGE_VALUES, data);
	}
#endif
}

Error UserValuesServer::_load_file() {
	entries.clear();
	encoded_size = DICTIONARY_HEADER_SIZE;
	loaded = true;
	dirty = false;
	save_failed = false;
	debugger_dirty = true;
	file_unmovable = false;
	const String source_path = _restore_temp_file() ? file_path : file_path + ".tmp";
	if (!FileAccess::exists(source_path)) {
		return OK;
	}
	const Error error = _read_file(source_path);
	if (error == OK) {
		if (_is_allowed_unencrypted(source_path)) {
			print_line(vformat("UserValuesServer: \"%s\" was not encrypted. Its values are loaded, and it is saved encrypted now.", file_path));
			// A failed save keeps the old file and the values; `dirty` tries it again after the next change and on quit.
			dirty = true;
			save();
		}
		return OK;
	}
	entries.clear();
	encoded_size = DICTIONARY_HEADER_SIZE;
	const String bad_path = file_path + ".bad";
	Ref<DirAccess> dir = DirAccess::create_for_path(file_path);
	const Error move_error = dir.is_valid() ? dir->replace_file(file_path, bad_path) : ERR_CANT_CREATE;
	if (move_error != OK) {
		file_unmovable = true;
		ERR_PRINT(vformat("UserValuesServer: \"%s\" failed to load and could not be moved to \"%s\". The values start empty.", file_path, bad_path));
		return error;
	}
	ERR_PRINT(vformat("UserValuesServer: \"%s\" failed to load. It was moved to \"%s\" and the values start empty.", file_path, bad_path));
	return error;
}

Ref<FileAccess> UserValuesServer::_open_file(const String &p_path, FileAccess::ModeFlags p_mode, Error &r_error) const {
	const String key = _get_encryption_key();
	if (key.is_empty() || (p_mode == FileAccess::READ && _is_allowed_unencrypted(p_path))) {
		return FileAccess::open(p_path, p_mode, &r_error);
	}
	Ref<FileAccess> file = FileAccess::open_encrypted_pass(p_path, p_mode, key);
	r_error = file.is_valid() ? OK : ERR_FILE_CORRUPT;
	return file;
}

Error UserValuesServer::_read_file(const String &p_path) {
	// The size is checked before the file is opened: an encrypted file is read and decrypted whole on open.
	const int64_t max_size = _get_max_size();
	const int64_t file_size = FileAccess::get_size(p_path);
	ERR_FAIL_COND_V_MSG(file_size > max_size + FILE_OVERHEAD, ERR_FILE_CORRUPT, vformat("UserValuesServer: \"%s\" is %d bytes, over application/user_values/max_size_kb (%d bytes).", p_path, file_size, max_size));
	Error error = OK;
	Ref<FileAccess> file = _open_file(p_path, FileAccess::READ, error);
	ERR_FAIL_COND_V_MSG(file.is_null(), error, vformat("UserValuesServer: cannot read \"%s\". With an encryption_key the key may be wrong or the file not encrypted.", p_path));

	const uint32_t magic = file->get_32();
	ERR_FAIL_COND_V_MSG(magic != FILE_MAGIC, ERR_FILE_UNRECOGNIZED, vformat("UserValuesServer: \"%s\" is not a user values file. An encrypted file needs application/user_values/encryption_key.", p_path));
	const uint32_t version = file->get_32();
	ERR_FAIL_COND_V_MSG(version == 0 || version > FILE_FORMAT_VERSION, ERR_FILE_UNRECOGNIZED, vformat("UserValuesServer: \"%s\" has the unknown format version %d.", p_path, version));
	const uint32_t length = file->get_32();
	ERR_FAIL_COND_V_MSG(int64_t(length) > max_size, ERR_FILE_CORRUPT, vformat("UserValuesServer: the values in \"%s\" are %d bytes, over application/user_values/max_size_kb (%d bytes).", p_path, length, max_size));
	const uint64_t remaining = file->get_length() - file->get_position();
	ERR_FAIL_COND_V_MSG(uint64_t(length) > remaining, ERR_FILE_CORRUPT, vformat("UserValuesServer: \"%s\" is cut off.", p_path));
	const Vector<uint8_t> payload = file->get_buffer(length);
	ERR_FAIL_COND_V_MSG(payload.size() != int64_t(length), ERR_FILE_CORRUPT, vformat("UserValuesServer: \"%s\" is cut off.", p_path));

	// Objects are never decoded: a changed file cannot load code.
	Variant data;
	error = decode_variant(data, payload.ptr(), payload.size(), nullptr, false);
	ERR_FAIL_COND_V_MSG(error != OK, ERR_FILE_CORRUPT, vformat("UserValuesServer: cannot decode \"%s\".", p_path));
	ERR_FAIL_COND_V_MSG(data.get_type() != Variant::DICTIONARY, ERR_FILE_CORRUPT, vformat("UserValuesServer: \"%s\" holds no dictionary.", p_path));

	const Dictionary dictionary = data;
	for (const KeyValue<Variant, Variant> &kv : dictionary) {
		if (kv.key.get_type() != Variant::STRING || !_is_storable(kv.value, 0)) {
			WARN_PRINT(vformat("UserValuesServer: skipped the value of \"%s\" in \"%s\": not a String key or not a storable value.", String(kv.key), p_path));
			continue;
		}
		const int key_size = _get_encoded_size(kv.key);
		const int value_size = _get_encoded_size(kv.value);
		if (key_size < 0 || value_size < 0) {
			continue;
		}
		Entry entry;
		entry.value = kv.value;
		entry.encoded_size = key_size + value_size;
		entries.insert(String(kv.key), entry);
		encoded_size += entry.encoded_size;
	}
	return OK;
}

Error UserValuesServer::set_value(const String &p_key, const Variant &p_value) {
	USER_VALUES_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_key.is_empty(), ERR_INVALID_PARAMETER, "UserValuesServer.set_value(): the key is empty.");
	ERR_FAIL_COND_V_MSG(!_is_storable(p_value, 0), ERR_INVALID_PARAMETER, vformat("UserValuesServer.set_value(): the value of \"%s\" is or holds an Object, RID, Callable or Signal. These are not stored.", p_key));
	_ensure_loaded();

	const Entry *old = entries.getptr(p_key);
	if (old && _is_same_value(old->value, p_value, 0)) {
		return OK;
	}
	const int key_size = _get_encoded_size(p_key);
	const int value_size = _get_encoded_size(p_value);
	ERR_FAIL_COND_V_MSG(key_size < 0 || value_size < 0, ERR_INVALID_PARAMETER, vformat("UserValuesServer.set_value(): the value of \"%s\" cannot be encoded.", p_key));
	const int old_size = old ? old->encoded_size : 0;
	const int64_t new_size = encoded_size - old_size + key_size + value_size;
	const int64_t max_size = _get_max_size();
	// A write that does not grow the values always passes, so a lowered limit never blocks making room.
	const bool grows = new_size > encoded_size;
	ERR_FAIL_COND_V_MSG(grows && new_size > max_size, ERR_OUT_OF_MEMORY, vformat("UserValuesServer.set_value(): \"%s\" would make the values %d bytes, over application/user_values/max_size_kb (%d bytes). Nothing changed.", p_key, new_size, max_size));

	Entry entry;
	entry.value = p_value.duplicate(true);
	entry.encoded_size = key_size + value_size;
	entries[p_key] = entry;
	encoded_size = new_size;
	_mark_changed();
	emit_signal(SNAME("value_changed"), p_key, p_value);
	return OK;
}

Variant UserValuesServer::get_value(const String &p_key, const Variant &p_default) {
	USER_VALUES_MAIN_THREAD_V(p_default);
	_ensure_loaded();
	const Entry *entry = entries.getptr(p_key);
	if (!entry) {
		return p_default;
	}
	// A copy: changing a returned array or dictionary does not change the stored value.
	return entry->value.duplicate(true);
}

bool UserValuesServer::has_value(const String &p_key) {
	USER_VALUES_MAIN_THREAD_V(false);
	_ensure_loaded();
	return entries.has(p_key);
}

void UserValuesServer::erase(const String &p_key) {
	USER_VALUES_MAIN_THREAD();
	_ensure_loaded();
	const Entry *entry = entries.getptr(p_key);
	if (!entry) {
		return;
	}
	encoded_size -= entry->encoded_size;
	entries.erase(p_key);
	_mark_changed();
	emit_signal(SNAME("value_changed"), p_key, Variant());
}

PackedStringArray UserValuesServer::get_keys() {
	USER_VALUES_MAIN_THREAD_V(PackedStringArray());
	_ensure_loaded();
	PackedStringArray keys;
	for (const KeyValue<String, Entry> &kv : entries) {
		keys.push_back(kv.key);
	}
	return keys;
}

void UserValuesServer::clear() {
	USER_VALUES_MAIN_THREAD();
	const PackedStringArray keys = get_keys();
	if (keys.is_empty()) {
		return;
	}
	entries.clear();
	encoded_size = DICTIONARY_HEADER_SIZE;
	_mark_changed();
	for (const String &key : keys) {
		emit_signal(SNAME("value_changed"), key, Variant());
	}
}

Ref<UserValues> UserValuesServer::get_values() {
	USER_VALUES_MAIN_THREAD_V(Ref<UserValues>());
	_ensure_loaded();
	Ref<UserValues> values;
	values.instantiate();
	// A deep copy: the server stays the only way to change the values (size limit, objects refused, save).
	values->set_values(TypedDictionary<String, Variant>(_to_dictionary().duplicate(true)));
	return values;
}

bool UserValuesServer::_is_written(const String &p_temp_path, int p_length) const {
	Error error = OK;
	Ref<FileAccess> file = _open_file(p_temp_path, FileAccess::READ, error);
	if (file.is_null()) {
		return false;
	}
	const uint32_t magic = file->get_32();
	const uint32_t version = file->get_32();
	const uint32_t length = file->get_32();
	return magic == FILE_MAGIC && version == FILE_FORMAT_VERSION && file->get_length() == uint64_t(FILE_HEADER_SIZE) + length && (p_length < 0 || length == uint32_t(p_length));
}

bool UserValuesServer::_restore_temp_file() const {
	const String temp_path = file_path + ".tmp";
	if (FileAccess::exists(file_path) || !FileAccess::exists(temp_path) || !_is_written(temp_path)) {
		return true;
	}
	Ref<DirAccess> dir = DirAccess::create_for_path(file_path);
	return dir.is_valid() && dir->replace_file(temp_path, file_path) == OK;
}

Error UserValuesServer::save() {
	USER_VALUES_MAIN_THREAD_V(ERR_UNAVAILABLE);
	_ensure_loaded();
	const Dictionary data = _to_dictionary();
	int length = 0;
	Error error = encode_variant(data, nullptr, length, false);
	ERR_FAIL_COND_V_MSG(error != OK, error, "UserValuesServer.save(): cannot encode the values.");
	Vector<uint8_t> payload;
	payload.resize(length);
	error = encode_variant(data, payload.ptrw(), length, false);
	ERR_FAIL_COND_V_MSG(error != OK, error, "UserValuesServer.save(): cannot encode the values.");

	if (file_unmovable) {
		save_failed = true;
		ERR_FAIL_V_MSG(ERR_FILE_CANT_WRITE, vformat("UserValuesServer.save(): \"%s\" failed to load and could not be moved to \".bad\"; it is not overwritten.", file_path));
	}
	const String folder = file_path.get_base_dir();
	if (!DirAccess::exists(folder)) {
		DirAccess::make_dir_recursive_absolute(folder);
	}
	// Written whole to <file>.tmp and moved over the old file: a failed write leaves the old file as it was.
	const String temp_path = file_path + ".tmp";
	if (!_restore_temp_file()) {
		save_failed = true;
		ERR_FAIL_V_MSG(ERR_FILE_CANT_WRITE, vformat("UserValuesServer.save(): \"%s\" is missing and its last copy \"%s\" could not be moved there; the copy is not overwritten.", file_path, temp_path));
	}
	const bool had_file = FileAccess::exists(file_path);
	Ref<FileAccess> file = _open_file(temp_path, FileAccess::WRITE, error);
	if (file.is_null()) {
		save_failed = true;
		ERR_FAIL_V_MSG(ERR_FILE_CANT_WRITE, vformat("UserValuesServer.save(): cannot open \"%s\" for writing.", temp_path));
	}
	bool stored = file->store_32(FILE_MAGIC);
	stored = stored && file->store_32(FILE_FORMAT_VERSION);
	stored = stored && file->store_32(uint32_t(length));
	stored = stored && file->store_buffer(payload);
	const Error file_error = file->get_error();
	file.unref(); // Closes the file; an encrypted file is written here.
	// Read back before the move: a short or broken <file>.tmp (disk full) never replaces the good file.
	const bool written = stored && (file_error == OK || file_error == ERR_FILE_EOF) && _is_written(temp_path, length);
	if (!written) {
		DirAccess::remove_absolute(temp_path);
		save_failed = true;
		ERR_FAIL_V_MSG(ERR_FILE_CANT_WRITE, vformat("UserValuesServer.save(): cannot write \"%s\".", temp_path));
	}
	Ref<DirAccess> dir = DirAccess::create_for_path(file_path);
	error = dir.is_valid() ? dir->replace_file(temp_path, file_path) : ERR_CANT_CREATE;
	if (error != OK) {
		save_failed = true;
		// On Windows a failed move can leave the old file gone: <file>.tmp is then the last copy.
		ERR_FAIL_COND_V_MSG(had_file && !FileAccess::exists(file_path), ERR_FILE_CANT_WRITE, vformat("UserValuesServer.save(): \"%s\" is gone after a failed move; the values are in \"%s\".", file_path, temp_path));
		DirAccess::remove_absolute(temp_path);
		ERR_FAIL_V_MSG(ERR_FILE_CANT_WRITE, vformat("UserValuesServer.save(): cannot move \"%s\" to \"%s\".", temp_path, file_path));
	}
	dirty = false;
	save_failed = false;
	next_save_msec = OS::get_singleton()->get_ticks_msec() + SAVE_INTERVAL_MSEC;
	return OK;
}

void UserValuesServer::set_file_path(const String &p_path) {
	ERR_FAIL_COND_MSG(p_path.is_empty(), "UserValuesServer: the file path is empty.");
	file_path = p_path;
	loaded = false;
	entries.clear();
	encoded_size = DICTIONARY_HEADER_SIZE;
	dirty = false;
	save_failed = false;
	file_unmovable = false;
}

Error UserValuesServer::reload() {
	USER_VALUES_MAIN_THREAD_V(ERR_UNAVAILABLE);
	return _load_file();
}

void UserValuesServer::start() {
	_ensure_loaded();
	_send_to_debugger();
}

void UserValuesServer::process() {
	if (!dirty && !debugger_dirty) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (dirty && !save_failed && now >= next_save_msec) {
		save();
	}
	if (debugger_dirty && loaded && now >= next_debugger_msec) {
		next_debugger_msec = now + DEBUGGER_INTERVAL_MSEC;
		_send_to_debugger();
	}
}

void UserValuesServer::finish() {
	if (dirty) {
		save();
	}
}

void UserValuesServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_value", "key", "value"), &UserValuesServer::set_value);
	ClassDB::bind_method(D_METHOD("get_value", "key", "default"), &UserValuesServer::get_value, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_value", "key"), &UserValuesServer::has_value);
	ClassDB::bind_method(D_METHOD("erase", "key"), &UserValuesServer::erase);
	ClassDB::bind_method(D_METHOD("get_keys"), &UserValuesServer::get_keys);
	ClassDB::bind_method(D_METHOD("clear"), &UserValuesServer::clear);
	ClassDB::bind_method(D_METHOD("save"), &UserValuesServer::save);
	ClassDB::bind_method(D_METHOD("get_values"), &UserValuesServer::get_values);

	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::STRING, "key"), PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
}

UserValuesServer::UserValuesServer() {
	if (!singleton) {
		singleton = this;
	}
	GLOBAL_DEF(PropertyInfo(Variant::INT, SETTING_MAX_SIZE_KB, PROPERTY_HINT_RANGE, "1,65536,1,or_greater,suffix:KB"), DEFAULT_MAX_SIZE_KB);
	GLOBAL_DEF(PropertyInfo(Variant::STRING, SETTING_ENCRYPTION_KEY, PROPERTY_HINT_PASSWORD), "");
	GLOBAL_DEF(SETTING_ALLOW_UNENCRYPTED_FILE, DEFAULT_ALLOW_UNENCRYPTED_FILE);
}

UserValuesServer::~UserValuesServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
