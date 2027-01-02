/**************************************************************************/
/*  user_values_server.h                                                  */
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

#include "core/io/file_access.h"
#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "servers/user_values/user_values.h"

// Small values a game keeps between runs (#759), like "tutorial seen" or the last save slot. Every Variant type
// without objects: objects, resources, RIDs, callables and signals are refused, so a changed file cannot load code.
// One binary file `user://user_values.bin`, written whole to `<file>.tmp` and moved over the old file. Saved at the
// end of a frame with changes (Main::iteration(), at most once per second) and on quit. Project settings `application/user_values/`:
// `max_size_kb` (a write over the limit fails and changes nothing), `encryption_key` (FileAccessEncrypted) and
// `allow_unencrypted_file` (#3220: with a key, a file from before the key loads too and is saved encrypted at once).
// The values load on the first call, or at the start of a game. Main thread only.
class UserValuesServer : public Object {
	GDCLASS(UserValuesServer, Object);

public:
	static constexpr const char *SETTING_MAX_SIZE_KB = "application/user_values/max_size_kb";
	static constexpr const char *SETTING_ENCRYPTION_KEY = "application/user_values/encryption_key";
	static constexpr const char *SETTING_ALLOW_UNENCRYPTED_FILE = "application/user_values/allow_unencrypted_file";
	static constexpr const char *DEFAULT_FILE_PATH = "user://user_values.bin";
	static constexpr int DEFAULT_MAX_SIZE_KB = 2048;
	static constexpr bool DEFAULT_ALLOW_UNENCRYPTED_FILE = true;
	// Debugger message with the current values as one Dictionary (editor: UserValuesDebuggerPlugin).
	static constexpr const char *DEBUGGER_CAPTURE = "user_values";
	static constexpr const char *DEBUGGER_MESSAGE_VALUES = "user_values:values";

private:
	// Magic, format version and payload length come before the payload (encode_variant of a Dictionary).
	static constexpr uint32_t FILE_MAGIC = 0x4C415655; // "UVAL" in little endian.
	static constexpr uint32_t FILE_FORMAT_VERSION = 1;
	static constexpr int DICTIONARY_HEADER_SIZE = 8; // Type and entry count of an encoded Dictionary.
	static constexpr int FILE_HEADER_SIZE = 12; // Magic, format version, payload length.
	static constexpr int64_t FILE_OVERHEAD = 64 * 1024; // Header and encryption on top of max_size_kb.
	// At most one automatic save and one debugger update per interval; save() and quit always write.
	static constexpr uint64_t SAVE_INTERVAL_MSEC = 1000;
	static constexpr uint64_t DEBUGGER_INTERVAL_MSEC = 500;

	struct Entry {
		Variant value;
		int encoded_size = 0; // Encoded key and value: the share of the entry in the size limit.
	};

	static UserValuesServer *singleton;

	HashMap<String, Entry> entries;
	int64_t encoded_size = DICTIONARY_HEADER_SIZE;
	String file_path = DEFAULT_FILE_PATH;
	bool loaded = false;
	bool dirty = false;
	bool save_failed = false; // The last save failed: process() waits for the next change instead of retrying every frame.
	bool debugger_dirty = false;
	uint64_t next_save_msec = 0;
	uint64_t next_debugger_msec = 0;
	bool file_unmovable = false; // A file that failed to load could not be moved to `.bad`: save() refuses to overwrite it.

	void _ensure_loaded();
	void _mark_changed();
	void _send_to_debugger();
	Dictionary _to_dictionary() const;
	int64_t _get_max_size() const;
	String _get_encryption_key() const;
	// True for a file without encryption that loads although a key is set (allow_unencrypted_file).
	bool _is_allowed_unencrypted(const String &p_path) const;
	static bool _is_storable(const Variant &p_value, int p_depth);
	// Same type, same container element types and same content.
	static bool _is_same_value(const Variant &p_a, const Variant &p_b, int p_depth);
	Ref<FileAccess> _open_file(const String &p_path, FileAccess::ModeFlags p_mode, Error &r_error) const;
	// Reads <file>.tmp back: complete, with the header of a payload of p_length bytes (-1: of any length).
	bool _is_written(const String &p_temp_path, int p_length = -1) const;
	// Moves a complete <file>.tmp to a missing <file>: the last copy after a failed move.
	// Returns false if such a <file>.tmp cannot be moved.
	bool _restore_temp_file() const;
	static int _get_encoded_size(const Variant &p_value);
	// Reads the file into `entries`; the caller has emptied them.
	Error _read_file(const String &p_path);
	// Empties the values and reads the file. A file that fails to load is moved to `<file>.bad` (an older one is
	// replaced), so a later save never overwrites it silently; the values then start empty.
	Error _load_file();

protected:
	static void _bind_methods();

public:
	static UserValuesServer *get_singleton() { return singleton; }

	Error set_value(const String &p_key, const Variant &p_value);
	Variant get_value(const String &p_key, const Variant &p_default = Variant());
	bool has_value(const String &p_key);
	void erase(const String &p_key);
	PackedStringArray get_keys();
	void clear();
	Error save();
	Ref<UserValues> get_values();

	// C++ only. The file; DEFAULT_FILE_PATH unless a test sets another one. Forgets the loaded values.
	void set_file_path(const String &p_path);
	// C++ only. Reads the file again and drops unsaved changes.
	Error reload();
	bool is_dirty() const { return dirty; }

	// Engine hooks, not bound. start(): Main::start() of a game loads the values and sends them to the debugger.
	void start();
	// Main::iteration(): saves a dirty file at the end of the frame, at most once per SAVE_INTERVAL_MSEC, and updates
	// the debugger view at most once per DEBUGGER_INTERVAL_MSEC.
	void process();
	// Main::cleanup(): saves a dirty file on quit.
	void finish();

	UserValuesServer();
	~UserValuesServer();
};
