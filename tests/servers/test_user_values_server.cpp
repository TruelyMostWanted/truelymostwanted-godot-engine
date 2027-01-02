/**************************************************************************/
/*  test_user_values_server.cpp                                           */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_user_values_server)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "core/object/callable_mp.h"
#include "servers/user_values/user_values_server.h"
#include "tests/test_utils.h"

namespace TestUserValuesServer {

static Array changes;

static void record_change(const String &p_key, const Variant &p_value) {
	Array arguments;
	arguments.push_back(p_key);
	arguments.push_back(p_value);
	changes.push_back(arguments);
}

static Array change(const String &p_key, const Variant &p_value) {
	Array result;
	result.push_back(p_key);
	result.push_back(p_value);
	return result;
}

static String make_file_path(const String &p_name) {
	const String folder = TestUtils::get_temp_path("user_values");
	DirAccess::make_dir_recursive_absolute(folder);
	const String path = folder.path_join(p_name + ".bin");
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(path + ".tmp");
	DirAccess::remove_absolute(path + ".bad");
	return path;
}

// A server of its own on a temporary file: the engine singleton and user:// stay untouched.
static UserValuesServer *make_server(const String &p_path) {
	UserValuesServer *server = memnew(UserValuesServer);
	server->set_file_path(p_path);
	return server;
}

static void set_project_setting(const String &p_name, const Variant &p_value) {
	ProjectSettings::get_singleton()->set_setting(p_name, p_value);
}

TEST_CASE("[UserValuesServer] Singleton is registered") {
	CHECK(UserValuesServer::get_singleton() != nullptr);
	CHECK(Engine::get_singleton()->has_singleton("UserValuesServer"));
	CHECK(ProjectSettings::get_singleton()->has_setting(UserValuesServer::SETTING_MAX_SIZE_KB));
	CHECK(ProjectSettings::get_singleton()->has_setting(UserValuesServer::SETTING_ENCRYPTION_KEY));
}

TEST_CASE("[UserValuesServer] Every value type survives save and load") {
	const String path = make_file_path("round_trip");
	UserValuesServer *server = make_server(path);

	Dictionary nested;
	nested["level"] = 3;
	nested["names"] = PackedStringArray({ "a", "b" });
	Array array;
	array.push_back(1);
	array.push_back("two");
	array.push_back(Vector2(3, 4));

	Dictionary expected;
	expected["bool"] = true;
	expected["int"] = int64_t(9007199254740993);
	expected["float"] = 0.125;
	expected["string"] = String("Hello");
	expected["string_name"] = StringName("hero");
	expected["vector2i"] = Vector2i(-2, 7);
	expected["vector3"] = Vector3(1.5, 2.5, 3.5);
	expected["color"] = Color(0.1, 0.2, 0.3, 0.4);
	expected["array"] = array;
	expected["dictionary"] = nested;
	expected["bytes"] = PackedByteArray({ 0, 1, 255 });
	expected["floats"] = PackedFloat32Array({ 0.5f, -1.0f });
	expected["null"] = Variant();

	for (const KeyValue<Variant, Variant> &kv : expected) {
		CHECK(server->set_value(kv.key, kv.value) == OK);
	}
	CHECK(server->is_dirty());
	CHECK(server->save() == OK);
	CHECK_FALSE(server->is_dirty());
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	memdelete(server);

	UserValuesServer *loaded = make_server(path);
	CHECK(loaded->get_keys().size() == expected.size());
	for (const KeyValue<Variant, Variant> &kv : expected) {
		const Variant value = loaded->get_value(kv.key, "missing");
		CHECK_MESSAGE(value.get_type() == kv.value.get_type(), String(kv.key));
		CHECK_MESSAGE(value == kv.value, String(kv.key));
	}
	CHECK(loaded->has_value("null"));
	CHECK(loaded->get_value("unknown", 42) == Variant(42));

	const Ref<UserValues> values = loaded->get_values();
	REQUIRE(values.is_valid());
	CHECK(values->get_values().size() == expected.size());
	CHECK(values->get_values()["string"] == Variant("Hello"));
	memdelete(loaded);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[UserValuesServer] Copies: returned containers do not change the stored values") {
	UserValuesServer *server = make_server(make_file_path("copies"));
	Array array;
	array.push_back(1);
	CHECK(server->set_value("list", array) == OK);
	array.push_back(2); // The caller's array: not stored.
	Array returned = server->get_value("list");
	returned.push_back(3);
	CHECK(Array(server->get_value("list")).size() == 1);

	Ref<UserValues> values = server->get_values();
	values->set_values(TypedDictionary<String, Variant>());
	CHECK(server->has_value("list"));
	memdelete(server);
}

TEST_CASE("[UserValuesServer] Objects, RIDs, callables and signals are refused") {
	UserValuesServer *server = make_server(make_file_path("objects"));
	Ref<Resource> resource;
	resource.instantiate();
	Array with_object;
	with_object.push_back(1);
	with_object.push_back(resource);
	Dictionary with_object_value;
	with_object_value["inner"] = resource;
	Dictionary deep;
	deep["outer"] = with_object;

	ERR_PRINT_OFF;
	CHECK(server->set_value("resource", resource) == ERR_INVALID_PARAMETER);
	CHECK(server->set_value("array", with_object) == ERR_INVALID_PARAMETER);
	CHECK(server->set_value("dictionary", with_object_value) == ERR_INVALID_PARAMETER);
	CHECK(server->set_value("deep", deep) == ERR_INVALID_PARAMETER);
	CHECK(server->set_value("rid", RID()) == ERR_INVALID_PARAMETER);
	CHECK(server->set_value("callable", callable_mp_static(&record_change)) == ERR_INVALID_PARAMETER);
	CHECK(server->set_value("", 1) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(server->get_keys().is_empty());
	CHECK_FALSE(server->is_dirty());
	memdelete(server);
}

TEST_CASE("[UserValuesServer] A file with an encoded object does not load") {
	const String path = make_file_path("object_file");
	Ref<Resource> resource;
	resource.instantiate();
	Dictionary data;
	data["resource"] = resource;
	int length = 0;
	REQUIRE(encode_variant(data, nullptr, length, true) == OK);
	Vector<uint8_t> payload;
	payload.resize(length);
	REQUIRE(encode_variant(data, payload.ptrw(), length, true) == OK);
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_32(0x4C415655); // "UVAL"
		file->store_32(1);
		file->store_32(uint32_t(length));
		file->store_buffer(payload);
	}

	UserValuesServer *server = make_server(path);
	ERR_PRINT_OFF;
	CHECK(server->reload() == ERR_FILE_CORRUPT);
	ERR_PRINT_ON;
	CHECK_FALSE(server->has_value("resource"));
	CHECK_FALSE(FileAccess::exists(path));
	CHECK(FileAccess::exists(path + ".bad"));
	memdelete(server);
	DirAccess::remove_absolute(path + ".bad");
}

TEST_CASE("[UserValuesServer] A write over max_size_kb fails and changes nothing") {
	const Variant old_limit = GLOBAL_GET(UserValuesServer::SETTING_MAX_SIZE_KB);
	set_project_setting(UserValuesServer::SETTING_MAX_SIZE_KB, 1);
	UserValuesServer *server = make_server(make_file_path("limit"));

	CHECK(server->set_value("name", "small") == OK);
	server->save();
	CHECK_FALSE(server->is_dirty());

	const String big = String("x").repeat(2000);
	ERR_PRINT_OFF;
	CHECK(server->set_value("big", big) == ERR_OUT_OF_MEMORY);
	CHECK(server->set_value("name", big) == ERR_OUT_OF_MEMORY);
	ERR_PRINT_ON;
	CHECK_FALSE(server->has_value("big"));
	CHECK(server->get_value("name") == Variant("small"));
	CHECK_FALSE(server->is_dirty());

	// Up to the limit still fits; a smaller value always does.
	CHECK(server->set_value("medium", String("y").repeat(900)) == OK);
	CHECK(server->set_value("medium", "z") == OK);

	set_project_setting(UserValuesServer::SETTING_MAX_SIZE_KB, old_limit);
	memdelete(server);
}

TEST_CASE("[UserValuesServer] A failed save leaves the old file") {
	const String path = make_file_path("atomic");
	UserValuesServer *server = make_server(path);
	CHECK(server->set_value("slot", 1) == OK);
	REQUIRE(server->save() == OK);
	const Vector<uint8_t> old_bytes = FileAccess::get_file_as_bytes(path);

	CHECK(server->set_value("slot", 2) == OK);
	// A folder where the temporary file goes: the write fails before the old file is touched.
	REQUIRE(DirAccess::make_dir_absolute(path + ".tmp") == OK);
	ERR_PRINT_OFF;
	CHECK(server->save() == ERR_FILE_CANT_WRITE);
	ERR_PRINT_ON;
	CHECK(server->is_dirty());
	CHECK(FileAccess::get_file_as_bytes(path) == old_bytes);
	DirAccess::remove_absolute(path + ".tmp");

	UserValuesServer *loaded = make_server(path);
	CHECK(loaded->get_value("slot") == Variant(1));
	memdelete(loaded);

	CHECK(server->save() == OK);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	memdelete(server);

	UserValuesServer *saved = make_server(path);
	CHECK(saved->get_value("slot") == Variant(2));
	memdelete(saved);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[UserValuesServer] Loads the temporary file when the file is missing") {
	const String path = make_file_path("restored");
	UserValuesServer *server = make_server(path);
	CHECK(server->set_value("slot", 1) == OK);
	REQUIRE(server->save() == OK);
	Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
	// What a failed move on Windows can leave: only the temporary file.
	REQUIRE(DirAccess::rename_absolute(path, path + ".tmp") == OK);
	CHECK(server->reload() == OK);
	CHECK(server->get_value("slot") == Variant(1));
	CHECK(FileAccess::exists(path));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);

	// Cut off: the values start empty.
	bytes.resize(bytes.size() - 1);
	{
		Ref<FileAccess> file = FileAccess::open(path + ".tmp", FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(bytes);
	}
	CHECK(server->reload() == OK);
	CHECK_FALSE(server->has_value("slot"));
	memdelete(server);
	DirAccess::remove_absolute(path + ".tmp");
}

TEST_CASE("[UserValuesServer] Encryption round trip and wrong key") {
	const String path = make_file_path("encrypted");
	const Variant old_key = GLOBAL_GET(UserValuesServer::SETTING_ENCRYPTION_KEY);
	set_project_setting(UserValuesServer::SETTING_ENCRYPTION_KEY, "secret key");

	UserValuesServer *server = make_server(path);
	CHECK(server->set_value("high_score", 1200) == OK);
	CHECK(server->set_value("name", "Ada") == OK);
	REQUIRE(server->save() == OK);
	memdelete(server);

	// An encrypted file, not a plain one.
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
		REQUIRE(file.is_valid());
		CHECK(file->get_32() != uint32_t(0x4C415655));
	}

	UserValuesServer *loaded = make_server(path);
	CHECK(loaded->get_value("high_score") == Variant(1200));
	CHECK(loaded->get_value("name") == Variant("Ada"));

	const Vector<uint8_t> encrypted_bytes = FileAccess::get_file_as_bytes(path);

	// A wrong key: the file is moved to .bad with its bytes, the values start empty, a save writes a fresh file.
	set_project_setting(UserValuesServer::SETTING_ENCRYPTION_KEY, "wrong key");
	ERR_PRINT_OFF;
	CHECK(loaded->reload() == ERR_FILE_CORRUPT);
	ERR_PRINT_ON;
	CHECK_FALSE(loaded->has_value("high_score"));
	CHECK_FALSE(FileAccess::exists(path));
	CHECK(FileAccess::get_file_as_bytes(path + ".bad") == encrypted_bytes);
	CHECK(loaded->set_value("name", "Grace") == OK);
	REQUIRE(loaded->save() == OK);
	CHECK(loaded->reload() == OK);
	CHECK(loaded->get_value("name") == Variant("Grace"));
	CHECK(FileAccess::get_file_as_bytes(path + ".bad") == encrypted_bytes);

	// No key for an encrypted file: not recognized, moved to .bad, which replaces the older one.
	const Vector<uint8_t> fresh_bytes = FileAccess::get_file_as_bytes(path);
	set_project_setting(UserValuesServer::SETTING_ENCRYPTION_KEY, "");
	ERR_PRINT_OFF;
	CHECK(loaded->reload() == ERR_FILE_UNRECOGNIZED);
	ERR_PRINT_ON;
	CHECK(loaded->get_keys().is_empty());
	CHECK(FileAccess::get_file_as_bytes(path + ".bad") == fresh_bytes);
	memdelete(loaded);

	set_project_setting(UserValuesServer::SETTING_ENCRYPTION_KEY, old_key);
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(path + ".bad");
}

// What a game without a key left behind: a file without encryption. Returns its bytes.
static Vector<uint8_t> make_unencrypted_file(const String &p_path) {
	set_project_setting(UserValuesServer::SETTING_ENCRYPTION_KEY, "");
	UserValuesServer *server = make_server(p_path);
	CHECK(server->set_value("high_score", 1200) == OK);
	CHECK(server->save() == OK);
	memdelete(server);
	return FileAccess::get_file_as_bytes(p_path);
}

TEST_CASE("[UserValuesServer] A file from before the key loads and is saved encrypted") {
	const String path = make_file_path("late_key");
	const Variant old_key = GLOBAL_GET(UserValuesServer::SETTING_ENCRYPTION_KEY);
	const Variant old_allow = GLOBAL_GET(UserValuesServer::SETTING_ALLOW_UNENCRYPTED_FILE);
	set_project_setting(UserValuesServer::SETTING_ALLOW_UNENCRYPTED_FILE, true);
	const Vector<uint8_t> old_bytes = make_unencrypted_file(path);
	set_project_setting(UserValuesServer::SETTING_ENCRYPTION_KEY, "late key");

	// The save fails (a folder where the temporary file goes): the old file stays, the values are there.
	REQUIRE(DirAccess::make_dir_absolute(path + ".tmp") == OK);
	UserValuesServer *server = make_server(path);
	ERR_PRINT_OFF;
	CHECK(server->reload() == OK);
	ERR_PRINT_ON;
	CHECK(server->get_value("high_score") == Variant(1200));
	CHECK(server->is_dirty()); // Tried again after the next change and on quit.
	CHECK(FileAccess::get_file_as_bytes(path) == old_bytes);
	memdelete(server);
	DirAccess::remove_absolute(path + ".tmp");

	// The next start: encrypted on load, without a change by the game.
	server = make_server(path);
	CHECK(server->get_value("high_score") == Variant(1200));
	CHECK_FALSE(server->is_dirty());
	CHECK_FALSE(FileAccess::exists(path + ".bad"));
	memdelete(server);

	// Only an encrypted file loads with the option off.
	set_project_setting(UserValuesServer::SETTING_ALLOW_UNENCRYPTED_FILE, false);
	server = make_server(path);
	CHECK(server->reload() == OK);
	CHECK(server->get_value("high_score") == Variant(1200));
	memdelete(server);

	set_project_setting(UserValuesServer::SETTING_ENCRYPTION_KEY, old_key);
	set_project_setting(UserValuesServer::SETTING_ALLOW_UNENCRYPTED_FILE, old_allow);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[UserValuesServer] With a key, a refused or cut-off file without encryption moves to .bad") {
	const String path = make_file_path("late_key_refused");
	const Variant old_key = GLOBAL_GET(UserValuesServer::SETTING_ENCRYPTION_KEY);
	const Variant old_allow = GLOBAL_GET(UserValuesServer::SETTING_ALLOW_UNENCRYPTED_FILE);

	// The option is off.
	Vector<uint8_t> bytes = make_unencrypted_file(path);
	set_project_setting(UserValuesServer::SETTING_ENCRYPTION_KEY, "late key");
	set_project_setting(UserValuesServer::SETTING_ALLOW_UNENCRYPTED_FILE, false);
	UserValuesServer *server = make_server(path);
	ERR_PRINT_OFF;
	CHECK(server->reload() == ERR_FILE_CORRUPT);
	ERR_PRINT_ON;
	CHECK(server->get_keys().is_empty());
	CHECK_FALSE(FileAccess::exists(path));
	CHECK(FileAccess::get_file_as_bytes(path + ".bad") == bytes);

	// The option is on, but the file is cut off.
	set_project_setting(UserValuesServer::SETTING_ALLOW_UNENCRYPTED_FILE, true);
	bytes.resize(bytes.size() - 1);
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(bytes);
	}
	ERR_PRINT_OFF;
	CHECK(server->reload() == ERR_FILE_CORRUPT);
	ERR_PRINT_ON;
	CHECK(server->get_keys().is_empty());
	CHECK_FALSE(FileAccess::exists(path));
	CHECK(FileAccess::get_file_as_bytes(path + ".bad") == bytes);
	memdelete(server);

	set_project_setting(UserValuesServer::SETTING_ENCRYPTION_KEY, old_key);
	set_project_setting(UserValuesServer::SETTING_ALLOW_UNENCRYPTED_FILE, old_allow);
	DirAccess::remove_absolute(path + ".bad");
}

TEST_CASE("[UserValuesServer] value_changed on set, erase and clear") {
	UserValuesServer *server = make_server(make_file_path("signal"));
	changes.clear();
	server->connect(SNAME("value_changed"), callable_mp_static(&record_change));

	CHECK(server->set_value("a", 1) == OK);
	CHECK(server->set_value("a", 1) == OK); // Equal: no signal.
	CHECK(server->set_value("a", 1.0) == OK); // Other type: a change.
	CHECK(server->set_value("b", "text") == OK);
	server->erase("a");
	server->erase("missing"); // Nothing to erase: no signal.
	CHECK(server->set_value("c", true) == OK);
	server->clear();
	server->clear(); // Already empty: no signal.

	Array expected;
	expected.push_back(change("a", 1));
	expected.push_back(change("a", 1.0));
	expected.push_back(change("b", "text"));
	expected.push_back(change("a", Variant()));
	expected.push_back(change("c", true));
	expected.push_back(change("b", Variant()));
	expected.push_back(change("c", Variant()));
	CHECK(changes == expected);
	CHECK(server->get_keys().is_empty());
	CHECK_FALSE(server->has_value("b"));
	changes.clear();
	memdelete(server);
}

TEST_CASE("[UserValuesServer] Erase and clear are saved") {
	const String path = make_file_path("erase_clear");
	UserValuesServer *server = make_server(path);
	CHECK(server->set_value("keep", 1) == OK);
	CHECK(server->set_value("drop", 2) == OK);
	server->erase("drop");
	REQUIRE(server->save() == OK);
	memdelete(server);

	UserValuesServer *loaded = make_server(path);
	CHECK(loaded->get_keys() == PackedStringArray({ "keep" }));
	loaded->clear();
	CHECK(loaded->is_dirty());
	loaded->finish(); // Saves on quit.
	CHECK_FALSE(loaded->is_dirty());
	memdelete(loaded);

	UserValuesServer *cleared = make_server(path);
	CHECK(cleared->get_keys().is_empty());
	memdelete(cleared);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[UserValuesServer] Typed containers of objects are refused") {
	UserValuesServer *server = make_server(make_file_path("typed_objects"));
	Array objects;
	objects.set_typed(Variant::OBJECT, SNAME("Resource"), Variant());
	Dictionary object_values;
	object_values.set_typed(Variant::STRING, StringName(), Variant(), Variant::OBJECT, SNAME("Resource"), Variant());
	Dictionary object_keys;
	object_keys.set_typed(Variant::OBJECT, SNAME("Resource"), Variant(), Variant::INT, StringName(), Variant());
	ERR_PRINT_OFF;
	CHECK(server->set_value("objects", objects) == ERR_INVALID_PARAMETER);
	CHECK(server->set_value("object_values", object_values) == ERR_INVALID_PARAMETER);
	CHECK(server->set_value("object_keys", object_keys) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(server->get_keys().is_empty());
	memdelete(server);
}

TEST_CASE("[UserValuesServer] Typed and untyped arrays with the same content differ") {
	UserValuesServer *server = make_server(make_file_path("typed_equality"));
	changes.clear();
	server->connect(SNAME("value_changed"), callable_mp_static(&record_change));
	Array typed;
	typed.set_typed(Variant::INT, StringName(), Variant());
	typed.push_back(1);
	Array untyped;
	untyped.push_back(1);
	CHECK(server->set_value("list", typed) == OK);
	CHECK(server->set_value("list", untyped) == OK);
	CHECK(server->set_value("list", untyped.duplicate()) == OK); // Equal: no signal.
	CHECK(changes.size() == 2);
	CHECK(Array(server->get_value("list")).is_typed() == false);
	changes.clear();
	memdelete(server);
}

TEST_CASE("[UserValuesServer] Frame-end save, at most once per interval") {
	const String path = make_file_path("frame_end");
	UserValuesServer *server = make_server(path);
	CHECK(server->set_value("slot", 1) == OK);
	server->process();
	CHECK_FALSE(server->is_dirty());
	CHECK(FileAccess::exists(path));

	CHECK(server->set_value("slot", 2) == OK);
	server->process(); // Within the interval: no second write.
	CHECK(server->is_dirty());
	UserValuesServer *between = make_server(path);
	CHECK(between->get_value("slot") == Variant(1));
	memdelete(between);

	server->finish(); // Quit always writes.
	CHECK_FALSE(server->is_dirty());
	memdelete(server);
	UserValuesServer *loaded = make_server(path);
	CHECK(loaded->get_value("slot") == Variant(2));
	memdelete(loaded);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[UserValuesServer] A cut-off file and a file over the limit move to .bad") {
	const String path = make_file_path("broken");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_32(0x4C415655); // "UVAL"
		file->store_32(1);
		file->store_32(100); // 100 bytes announced, 10 written.
		file->store_buffer(Vector<uint8_t>({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 }));
	}
	UserValuesServer *server = make_server(path);
	ERR_PRINT_OFF;
	CHECK(server->reload() == ERR_FILE_CORRUPT);
	ERR_PRINT_ON;
	CHECK_FALSE(FileAccess::exists(path));
	CHECK(FileAccess::exists(path + ".bad"));

	CHECK(server->set_value("big", String("x").repeat(2000)) == OK);
	REQUIRE(server->save() == OK);
	const Variant old_limit = GLOBAL_GET(UserValuesServer::SETTING_MAX_SIZE_KB);
	set_project_setting(UserValuesServer::SETTING_MAX_SIZE_KB, 1);
	const Vector<uint8_t> big_bytes = FileAccess::get_file_as_bytes(path);
	ERR_PRINT_OFF;
	CHECK(server->reload() == ERR_FILE_CORRUPT);
	ERR_PRINT_ON;
	CHECK(server->get_keys().is_empty());
	CHECK(FileAccess::get_file_as_bytes(path + ".bad") == big_bytes);
	set_project_setting(UserValuesServer::SETTING_MAX_SIZE_KB, old_limit);
	memdelete(server);
	DirAccess::remove_absolute(path + ".bad");
}

TEST_CASE("[UserValuesServer] A broken file that cannot move to .bad is never overwritten") {
	const String path = make_file_path("unmovable");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("not a user values file");
	}
	const Vector<uint8_t> old_bytes = FileAccess::get_file_as_bytes(path);
	// A folder where the .bad file goes: the move fails.
	REQUIRE(DirAccess::make_dir_absolute(path + ".bad") == OK);

	UserValuesServer *server = make_server(path);
	ERR_PRINT_OFF;
	CHECK(server->reload() == ERR_FILE_UNRECOGNIZED);
	CHECK(server->set_value("slot", 1) == OK);
	CHECK(server->save() == ERR_FILE_CANT_WRITE);
	ERR_PRINT_ON;
	CHECK(FileAccess::get_file_as_bytes(path) == old_bytes);
	memdelete(server);
	DirAccess::remove_absolute(path + ".bad");
	DirAccess::remove_absolute(path);
}

} // namespace TestUserValuesServer
