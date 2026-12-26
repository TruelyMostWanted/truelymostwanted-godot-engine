/**************************************************************************/
/*  test_scene_notification_server.cpp                                    */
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

TEST_FORCE_LINK(test_scene_notification_server)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/script_instance.h"
#include "core/object/script_language.h"
#include "core/os/thread.h"
#include "core/templates/hash_set.h"
#include "scene/2d/marker_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/main/node.h"
#include "scene/main/scene_notification_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_tools.h"

#ifdef DEBUG_ENABLED
#include "core/debugger/engine_debugger.h"
#include "core/debugger/script_debugger.h"
#include "core/io/marshalls.h"
#include "core/os/os.h"
#include "scene/2d/light_2d.h"
#endif // DEBUG_ENABLED

#include "modules/modules_enabled.gen.h" // For gdscript.
#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif // MODULE_GDSCRIPT_ENABLED

namespace TestSceneNotificationServer {

// Names stay registered for the whole test run, so every test uses names of its own.

TEST_CASE("[SceneNotificationServer] REQ-1: every name gets its own number") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	CHECK(SceneNotificationServer::FIRST_NOTIFICATION == 1000000000);

	const int night = server->register_notification("req1/village/night");
	const int rain = server->register_notification("req1/weather/rain");
	CHECK(night >= SceneNotificationServer::FIRST_NOTIFICATION);
	CHECK(rain >= SceneNotificationServer::FIRST_NOTIFICATION);
	CHECK(night != rain);
}

struct ErrorTexts {
	int count = 0;
	String last;
	String last_function;
};

static void record_error_text(void *p_userdata, const char *p_function, const char *, int, const char *, const char *p_message, bool, ErrorHandlerType) {
	ErrorTexts *texts = static_cast<ErrorTexts *>(p_userdata);
	texts->count++;
	texts->last = String::utf8(p_message);
	texts->last_function = String::utf8(p_function);
}

// Records errors without printing them.
struct ErrorRecorder {
	ErrorTexts errors;
	ErrorHandlerList handler;

	ErrorRecorder() {
		handler.errfunc = record_error_text;
		handler.userdata = &errors;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

TEST_CASE("[SceneNotificationServer] REQ-1: an empty name is an error") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();

	ErrorRecorder recorder;
	const int number = server->register_notification(StringName());
	CHECK(number == -1);
	CHECK(recorder.errors.count == 1);
	CHECK(recorder.errors.last == "A notification needs a name, for example \"village/night\".");
	CHECK_FALSE(server->has_notification(StringName()));
}

TEST_CASE("[SceneNotificationServer] REQ-2: the same name gives the same number") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();

	const int lamp = server->register_notification("req2/village/night");
	server->register_notification("req2/other");
	const int shop = server->register_notification("req2/village/night");
	CHECK(lamp == shop);
}

#ifdef THREADS_ENABLED
static constexpr int SHARED_NAME_COUNT = 100;

struct Registration {
	StringName own_name;
	int shared_numbers[SHARED_NAME_COUNT] = {};
	int own_number = 0;
};

static void register_from_thread(void *p_userdata) {
	Registration *registration = static_cast<Registration *>(p_userdata);
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	for (int i = 0; i < SHARED_NAME_COUNT; i++) {
		registration->shared_numbers[i] = server->register_notification("req2/shared" + itos(i));
	}
	registration->own_number = server->register_notification(registration->own_name);
}

TEST_CASE("[SceneNotificationServer] REQ-2: threads get one number per name") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();

	Registration registrations[4];
	Thread threads[4];
	for (int i = 0; i < 4; i++) {
		registrations[i].own_name = "req2/own" + itos(i);
		threads[i].start(register_from_thread, &registrations[i]);
	}
	for (int i = 0; i < 4; i++) {
		threads[i].wait_to_finish();
	}

	HashSet<int> own_numbers;
	for (const Registration &registration : registrations) {
		CHECK(server->get_notification_name(registration.own_number) == registration.own_name);
		own_numbers.insert(registration.own_number);
	}
	CHECK(own_numbers.size() == 4);

	for (int i = 0; i < SHARED_NAME_COUNT; i++) {
		const StringName name = "req2/shared" + itos(i);
		const int number = server->register_notification(name);
		CHECK(server->get_notification_name(number) == name);
		for (const Registration &registration : registrations) {
			INFO(vformat("%s, %s", name, registration.own_name));
			CHECK(registration.shared_numbers[i] == number);
		}
	}
}
#endif // THREADS_ENABLED

TEST_CASE("[SceneNotificationServer] REQ-3: no number is one of Godot's own") {
	LocalVector<StringName> classes;
	ClassDB::get_class_list(classes);

	int found = 0;
	for (const StringName &class_name : classes) {
		List<String> constants;
		ClassDB::get_integer_constant_list(class_name, &constants, true);
		for (const String &constant : constants) {
			if (constant.begins_with("NOTIFICATION_")) {
				found++;
				INFO(vformat("%s.%s", class_name, constant));
				CHECK(ClassDB::get_integer_constant(class_name, constant) < SceneNotificationServer::FIRST_NOTIFICATION);
			}
		}
	}
	CHECK(found > 0);
	CHECK(ClassDB::get_integer_constant("SceneNotificationServer", "FIRST_NOTIFICATION") == SceneNotificationServer::FIRST_NOTIFICATION);
}

TEST_CASE("[SceneNotificationServer] REQ-4: ask for a name and turn a number back") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();

	ErrorDetector errors;
	CHECK_FALSE(server->has_notification("req4/village/night"));
	const int night = server->register_notification("req4/village/night");
	CHECK(server->has_notification("req4/village/night"));
	CHECK(server->get_notification_name(night) == StringName("req4/village/night"));

	CHECK_FALSE(server->has_notification("req4/unknown"));
	CHECK(server->get_notification_name(INT32_MIN) == StringName());
	CHECK(server->get_notification_name(-1) == StringName());
	CHECK(server->get_notification_name(41) == StringName());
	CHECK(server->get_notification_name(SceneNotificationServer::FIRST_NOTIFICATION - 1) == StringName());
	CHECK(server->get_notification_name(INT32_MAX) == StringName());
	CHECK_FALSE(errors.has_error);
}

// Names of notifications look like "req5/night". The log only holds the last part.
static int number_of(const String &p_name) {
	return SceneNotificationServer::get_singleton()->register_notification(p_name);
}

static String short_name(int p_notification) {
	return String(SceneNotificationServer::get_singleton()->get_notification_name(p_notification)).get_file();
}

static constexpr Node *NO_NODE = nullptr; // RequiredParam does not take a plain nullptr.

typedef void (*Reaction)(Node *p_node, const String &p_notification);

// A village in the scene tree that logs in one list who was told and when `notification_sent` came.
struct Village {
	static inline Village *current = nullptr;

	PackedStringArray log;
	ObjectID root_id;

	static void log_sent(int p_notification, int p_node_count) {
		current->log.push_back(vformat("sent %s %d", short_name(p_notification), p_node_count));
	}

	Node *add_node(const String &p_name, Node *p_parent, Node *p_node = nullptr) {
		Node *node = p_node ? p_node : memnew(Node);
		node->set_name(p_name);
		p_parent->add_child(node);
		return node;
	}

	Node *add_receiver(const String &p_name, Node *p_parent, Reaction p_reaction = nullptr);
	Node *add_typed_receiver(const String &p_name, Node *p_parent, Node *p_node, const Ref<Script> &p_script = Ref<Script>());

	Node *get_root() const { return ObjectDB::get_instance<Node>(root_id); }

	// The log since the last call.
	String take_log() {
		const String text = String(", ").join(log);
		log.clear();
		return text;
	}

	Village(Reaction p_reaction = nullptr) {
		current = this;
		root_id = add_receiver("Village", SceneTree::get_singleton()->get_root(), p_reaction)->get_instance_id();
		SceneNotificationServer::get_singleton()->connect("notification_sent", callable_mp_static(&Village::log_sent));
	}
	~Village() {
		SceneNotificationServer::get_singleton()->disconnect("notification_sent", callable_mp_static(&Village::log_sent));
		if (get_root()) {
			memdelete(get_root());
		}
		current = nullptr;
	}
};

// Stands for a script with `_notification`.
class ReceiverScriptInstance : public ScriptInstance {
	Node *node = nullptr;
	Reaction reaction = nullptr;
	bool placeholder = false;
	Ref<Script> script;

public:
	bool set(const StringName &p_name, const Variant &p_value) override { return false; }
	bool get(const StringName &p_name, Variant &r_ret) const override { return false; }
	void get_property_list(List<PropertyInfo> *r_properties) const override {}
	Variant::Type get_property_type(const StringName &p_name, bool *r_is_valid) const override { return Variant::NIL; }
	void validate_property(PropertyInfo &p_property) const override {}
	bool property_can_revert(const StringName &p_name) const override { return false; }
	bool property_get_revert(const StringName &p_name, Variant &r_ret) const override { return false; }
	void get_method_list(List<MethodInfo> *r_list) const override {}
	bool has_method(const StringName &p_method) const override { return p_method == StringName("_notification"); }
	Variant callp(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error) override {
		r_error.error = Callable::CallError::CALL_ERROR_INVALID_METHOD;
		return Variant();
	}
	void notification(int p_notification, bool p_reversed = false) override {
		if (p_notification >= SceneNotificationServer::FIRST_NOTIFICATION) {
			const String text = short_name(p_notification);
			Village::current->log.push_back(vformat("%s %s", node->get_name(), text));
			if (reaction) {
				reaction(node, text);
			}
		}
	}
	bool is_placeholder() const override { return placeholder; }
	Script *get_script() const override { return script.ptr(); }
	const Variant get_rpc_config() const override { return Variant(); }
	ScriptLanguage *get_language() override { return nullptr; }

	ReceiverScriptInstance(Node *p_node, Reaction p_reaction, bool p_placeholder = false, const Ref<Script> &p_script = Ref<Script>()) :
			node(p_node), reaction(p_reaction), placeholder(p_placeholder), script(p_script) {}
};

Node *Village::add_receiver(const String &p_name, Node *p_parent, Reaction p_reaction) {
	Node *node = add_node(p_name, p_parent);
	node->set_script_instance(memnew(ReceiverScriptInstance(node, p_reaction)));
	return node;
}

Node *Village::add_typed_receiver(const String &p_name, Node *p_parent, Node *p_node, const Ref<Script> &p_script) {
	add_node(p_name, p_parent, p_node);
	p_node->set_script_instance(memnew(ReceiverScriptInstance(p_node, nullptr, false, p_script)));
	return p_node;
}

// Only has a path and a base script.
class PathScript final : public Script {
	Ref<Script> base;

public:
	bool can_instantiate() const override { return false; }
	Ref<Script> get_base_script() const override { return base; }
	StringName get_global_name() const override { return StringName(); }
	bool inherits_script(const Ref<Script> &p_script) const override { return false; }
	StringName get_instance_base_type() const override { return SNAME("Node"); }
	ScriptInstance *instance_create(Object *p_this) override { return nullptr; }
	bool has_source_code() const override { return false; }
	String get_source_code() const override { return String(); }
	void set_source_code(const String &p_code) override {}
	Error reload(bool p_keep_state = false) override { return OK; }
#ifdef TOOLS_ENABLED
	StringName get_doc_class_name() const override { return StringName(); }
	Vector<DocData::ClassDoc> get_documentation() const override { return Vector<DocData::ClassDoc>(); }
	String get_class_icon_path() const override { return String(); }
#endif // TOOLS_ENABLED
	bool has_method(const StringName &p_method) const override { return false; }
	MethodInfo get_method_info(const StringName &p_method) const override { return MethodInfo(); }
	bool is_tool() const override { return false; }
	bool is_script_valid() const override { return true; }
	bool is_abstract() const override { return false; }
	ScriptLanguage *get_language() const override { return nullptr; }
	bool has_script_signal(const StringName &p_signal) const override { return false; }
	void get_script_signal_list(List<MethodInfo> *r_signals) const override {}
	bool get_property_default_value(const StringName &p_property, Variant &r_value) const override { return false; }
	void get_script_method_list(List<MethodInfo> *r_list) const override {}
	void get_script_property_list(List<PropertyInfo> *r_list) const override {}
	const Variant get_rpc_config() const override { return Variant(); }

	PathScript(const String &p_path, const Ref<Script> &p_base = Ref<Script>()) :
			base(p_base) {
		set_path(p_path);
	}
};

static void write_file(const String &p_path, const String &p_text) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(p_text);
}

static void next_frame() {
	SceneTree::get_singleton()->process(0);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-5, REQ-9, REQ-10: all nodes that can react, parents before children") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *tree = village.add_node("Tree", village.get_root());
	village.add_receiver("Bird", tree);
	Node *market = village.add_receiver("Market", village.get_root());
	village.add_receiver("Lamp", market);
	Node *preview = village.add_node("Preview", market);
	preview->set_script_instance(memnew(ReceiverScriptInstance(preview, nullptr, true)));
	Node *shelved = memnew(Node);
	shelved->set_script_instance(memnew(ReceiverScriptInstance(shelved, nullptr)));

	CHECK(server->send_to_all(number_of("req5/night")) == 4);
	CHECK(village.take_log() == "Village night, Bird night, Market night, Lamp night, sent night 4");
	memdelete(shelved);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-5: internal children are nodes of the scene tree too") {
	Village village;
	Node *lamp = village.add_receiver("Lamp", village.get_root());
	village.get_root()->remove_child(lamp);
	village.get_root()->add_child(lamp, false, Node::INTERNAL_MODE_FRONT);

	CHECK(SceneNotificationServer::get_singleton()->send_to_all(number_of("req5/internal/night")) == 2);
	CHECK(village.take_log() == "Village night, Lamp night, sent night 2");
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-6: one node and everything below it") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *market = village.add_receiver("Market", village.get_root());
	village.add_receiver("Lamp", village.add_node("Tree", market));
	village.add_receiver("Bird", village.get_root());

	CHECK(server->send_to_subtree(market, number_of("req6/night")) == 2);
	CHECK(village.take_log() == "Market night, Lamp night, sent night 2");
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-7: a group, in the order of the scene tree") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *market = village.add_node("Market", village.get_root());
	Node *baker = village.add_receiver("Baker", market);
	village.add_receiver("Oven", baker);
	Node *sign = village.add_node("Sign", market);
	Node *harbor = village.add_node("Harbor", village.get_root());
	Node *fisher = village.add_receiver("Fisher", harbor);
	for (Node *node : { fisher, sign, baker }) {
		node->add_to_group("req7/shops");
	}
	const int night = number_of("req7/night");

	CHECK(server->send_to_group("req7/shops", night) == 2);
	CHECK(village.take_log() == "Baker night, Fisher night, sent night 2");

	village.get_root()->move_child(harbor, 0);
	CHECK(server->send_to_group("req7/shops", night) == 2);
	CHECK(village.take_log() == "Fisher night, Baker night, sent night 2");

	CHECK(server->send_to_group("req7/shops", night, 1) == 2);
	CHECK(village.take_log() == "Fisher night");
	next_frame();
	next_frame();
	CHECK(village.take_log() == "Baker night, sent night 2");
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-8: an engine class and what extends it") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *market = village.add_receiver("Market", village.get_root());
	village.add_typed_receiver("Lamp", market, memnew(Node2D));
	village.add_typed_receiver("Sign", market, memnew(Marker2D));
	village.add_node("Tree", market, memnew(Node2D)); // Matches, but cannot react.
	const int night = number_of("req8/engine/night");

	CHECK(server->send_to_type("Node2D", night) == 2);
	CHECK(village.take_log() == "Lamp night, Sign night, sent night 2");
	CHECK(server->send_to_type("Marker2D", night) == 1);
	CHECK(village.take_log() == "Sign night, sent night 1");
	CHECK(server->send_to_type("Node", night) == 4);
	CHECK(village.take_log() == "Village night, Market night, Lamp night, Sign night, sent night 4");

	CHECK(server->send_to_type("Node2D", night, 1) == 2);
	CHECK(village.take_log() == "Lamp night");
	next_frame();
	next_frame();
	CHECK(village.take_log() == "Sign night, sent night 2");
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-8: a class_name or the path of a script and what extends it") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	const Ref<Script> animal = memnew(PathScript("res://req8_animal.gd"));
	const Ref<Script> bird = memnew(PathScript("res://req8_bird.gd", animal));
	const Ref<Script> lamp = memnew(PathScript("res://req8_lamp.gd"));
	Node *lamp_node = village.add_typed_receiver("Lamp", village.get_root(), memnew(Node), lamp);
	Node *cow = village.add_typed_receiver("Cow", lamp_node, memnew(Node), animal);
	village.add_typed_receiver("Bird", cow, memnew(Node), bird);
	const int night = number_of("req8/script/night");

	ScriptServer::add_global_class("Req8Animal", "Node", "Req8Language", "res://req8_animal.gd", false, false);
	CHECK(server->send_to_type("Req8Animal", night) == 2);
	ScriptServer::remove_global_class("Req8Animal");
	CHECK(village.take_log() == "Cow night, Bird night, sent night 2");

	CHECK(server->send_to_type("res://req8_animal.gd", night) == 2);
	CHECK(village.take_log() == "Cow night, Bird night, sent night 2");
	CHECK(server->send_to_type("res://req8_bird.gd", night) == 1);
	CHECK(village.take_log() == "Bird night, sent night 1");
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-11: spread over frames, one after the other") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	for (int i = 1; i <= 4; i++) {
		village.add_receiver("Lamp" + itos(i), village.get_root());
	}

	CHECK(server->send_to_all(number_of("req11/night"), 2) == 5);
	CHECK(village.take_log() == "Village night, Lamp1 night");
	CHECK(server->send_to_all(number_of("req11/day"), 3) == 5);
	CHECK(village.take_log().is_empty());

	next_frame(); // The frame of the call: its nodes are told already.
	CHECK(village.take_log().is_empty());
	next_frame();
	CHECK(village.take_log() == "Lamp2 night, Lamp3 night");
	next_frame();
	CHECK(village.take_log() == "Lamp4 night, sent night 5");
	next_frame();
	CHECK(village.take_log() == "Village day, Lamp1 day, Lamp2 day");
	next_frame();
	CHECK(village.take_log() == "Lamp3 day, Lamp4 day, sent day 5");
	next_frame();
	CHECK(village.take_log().is_empty());
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-12: night before day, also while night is spread") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	village.add_receiver("Lamp1", village.get_root());
	Node *lamp2 = village.add_receiver("Lamp2", village.get_root());
	village.add_receiver("Lamp3", village.get_root());
	const int night = number_of("req12/night");
	const int day = number_of("req12/day");

	SUBCASE("Day for all") {
		server->send_to_all(night, 1);
		CHECK(server->send_to_all(day) == 4);
		CHECK(village.take_log() == "Village night, Village day, Lamp1 night, Lamp1 day, Lamp2 night, Lamp2 day, Lamp3 night, sent night 4, Lamp3 day, sent day 4");
		next_frame();
		next_frame();
		CHECK(village.take_log().is_empty());
	}

	SUBCASE("Day for one lamp") {
		server->send_to_all(night, 1);
		CHECK(server->send_to_subtree(lamp2, day) == 1);
		CHECK(village.take_log() == "Village night, Lamp2 night, Lamp2 day, sent day 1");
		CHECK(server->send_to_subtree(lamp2, day) == 1);
		CHECK(village.take_log() == "Lamp2 day, sent day 1");
		next_frame();
		next_frame();
		CHECK(village.take_log() == "Lamp1 night");
		next_frame();
		CHECK(village.take_log() == "Lamp3 night, sent night 4");
	}

	SUBCASE("A waiting sending counts as older too") {
		server->send_to_all(night, 1);
		server->send_to_all(number_of("req12/rain"), 1);
		server->send_to_subtree(lamp2, day);
		CHECK(village.take_log() == "Village night, Lamp2 night, Lamp2 rain, Lamp2 day, sent day 1");
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-12: a node that sends to itself hears the older ones first") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *lamp = village.add_receiver("Lamp", village.get_root(), [](Node *p_node, const String &p_notification) {
		if (p_notification == "night") {
			SceneNotificationServer::get_singleton()->send_to_subtree(p_node, number_of("req12/self/rain"));
		}
	});

	server->send_to_all(number_of("req12/self/night"), 1);
	CHECK(server->send_to_subtree(lamp, number_of("req12/self/day")) == 1);
	CHECK(village.take_log() == "Village night, Lamp night, Lamp day, sent day 1, Lamp rain, sent rain 1, sent night 2");
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-13: gone nodes are skipped, later ones are not told") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *freed = village.add_receiver("Freed", village.get_root());
	Node *removed = village.add_receiver("Removed", village.get_root());
	village.add_receiver("Lamp", village.get_root());

	ErrorDetector errors;
	CHECK(server->send_to_all(number_of("req13/night"), 1) == 4);
	memdelete(freed);
	village.get_root()->remove_child(removed);
	village.add_receiver("Later", village.get_root());
	next_frame();
	next_frame();
	CHECK(village.take_log() == "Village night, Lamp night, sent night 2");
	CHECK_FALSE(errors.has_error);
	memdelete(removed);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-13: a lamp that leaves at night does not hear day") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *lamp = village.add_receiver("Lamp", village.get_root(), [](Node *p_node, const String &p_notification) {
		p_node->get_parent()->remove_child(p_node);
	});
	village.add_receiver("Bird", village.get_root());

	ErrorDetector errors;
	server->send_to_all(number_of("req13/leave/night"), 1);
	CHECK(server->send_to_all(number_of("req13/leave/day")) == 3);
	CHECK(village.take_log() == "Village night, Village day, Lamp night, Bird night, sent night 3, Bird day, sent day 2");
	CHECK_FALSE(errors.has_error);
	memdelete(lamp);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-13: a waiting sending ends if all its nodes are gone") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *market = village.add_receiver("Market", village.get_root());
	village.add_receiver("Lamp", market);

	server->send_to_all(number_of("req13/wait/night"), 2);
	CHECK(server->send_to_subtree(market, number_of("req13/wait/rain"), 1) == 2);
	CHECK(server->send_to_all(number_of("req13/wait/day"), 5) == 3);
	memdelete(market);
	CHECK(village.take_log() == "Village night, Market night");
	for (int i = 0; i < 4; i++) {
		next_frame();
	}
	CHECK(village.take_log() == "sent night 2, sent rain 0, Village day, sent day 1");
}

static void leave_and_come_back(Node *p_node) {
	Node *parent = p_node->get_parent();
	parent->remove_child(p_node);
	parent->add_child(p_node);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-13: a node that left before its turn is skipped, also if it came back") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *market = village.add_receiver("Market", village.get_root());
	village.add_receiver("Stall", market);
	village.add_receiver("Lamp", village.get_root());
	Node *bird = village.add_receiver("Bird", village.get_root());
	const int night = number_of("req13/back/night");
	const int day = number_of("req13/back/day");

	SUBCASE("At the front of the list") {
		CHECK(server->send_to_all(night, 1) == 5);
		leave_and_come_back(market);
		for (int i = 0; i < 5; i++) {
			next_frame();
		}
		CHECK(village.take_log() == "Village night, Lamp night, Bird night, sent night 3");
	}

	SUBCASE("At the back of the list") {
		CHECK(server->send_to_all(night, 1) == 5);
		leave_and_come_back(bird);
		for (int i = 0; i < 5; i++) {
			next_frame();
		}
		CHECK(village.take_log() == "Village night, Market night, Stall night, Lamp night, sent night 4");
	}

	SUBCASE("A sending at once that starts later tells it") {
		server->send_to_all(night, 1);
		leave_and_come_back(market);
		CHECK(server->send_to_all(day) == 5);
		CHECK(village.take_log() == "Village night, Village day, Lamp night, Lamp day, Bird night, sent night 3, Bird day, Market day, Stall day, sent day 5");
	}

	SUBCASE("A waiting sending that starts later tells it") {
		server->send_to_all(night, 1);
		server->send_to_all(number_of("req13/back/rain"), 5);
		CHECK(village.take_log() == "Village night");
		leave_and_come_back(bird);
		CHECK(server->send_to_all(day, 5) == 5);
		for (int i = 0; i < 4; i++) {
			next_frame();
		}
		CHECK(village.take_log() == "Market night, Stall night, Lamp night, sent night 4");
		next_frame();
		CHECK(village.take_log() == "Village rain, Market rain, Stall rain, Lamp rain, sent rain 4");
		next_frame();
		CHECK(village.take_log() == "Village day, Market day, Stall day, Lamp day, Bird day, sent day 5");
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-13: nodes that leave and come back inside a notification are skipped") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	ErrorDetector errors;

	SUBCASE("Other nodes, at the front and at the back") {
		village.add_receiver("Lamp1", village.get_root(), [](Node *p_node, const String &p_notification) {
			leave_and_come_back(p_node->get_parent()->get_node(NodePath("Lamp2")));
			leave_and_come_back(p_node->get_parent()->get_node(NodePath("Lamp4")));
		});
		for (int i = 2; i <= 4; i++) {
			village.add_receiver("Lamp" + itos(i), village.get_root());
		}
		CHECK(server->send_to_all(number_of("req13/inside/night")) == 5);
		CHECK(village.take_log() == "Village night, Lamp1 night, Lamp3 night, sent night 3");
	}

	SUBCASE("The node itself, while an older sending tells it") {
		village.add_receiver("Lamp", village.get_root(), [](Node *p_node, const String &p_notification) {
			leave_and_come_back(p_node);
		});
		village.add_receiver("Bird", village.get_root());
		server->send_to_all(number_of("req13/inside/night"), 1);
		CHECK(server->send_to_all(number_of("req13/inside/day")) == 3);
		CHECK(village.take_log() == "Village night, Village day, Lamp night, Bird night, sent night 3, Bird day, sent day 2");
	}
	CHECK_FALSE(errors.has_error);
}

static int branch_nodes_per_frame = 0;
static int branch_chosen_count = 0;

static void send_from_branch() {
	branch_chosen_count = SceneNotificationServer::get_singleton()->send_to_all(number_of("req10/branch/night"), branch_nodes_per_frame);
}

static void send_from_child(Node *p_child) {
	send_from_branch();
}

// `tree_entered` and `tree_exiting` come directly after `_enter_tree()` and `_exit_tree()`: the children are outside then.
TEST_CASE("[SceneTree][SceneNotificationServer] REQ-10, REQ-13: children that are not in the scene tree at the call are not chosen") {
	Village village;
	Node *root = village.get_root();
	Node *market = village.add_receiver("Market", root);
	village.add_receiver("Stall", village.add_receiver("Lamp", market));

	SUBCASE("Entering") {
		root->remove_child(market);
		market->connect("tree_entered", callable_mp_static(send_from_branch), Object::CONNECT_ONE_SHOT);

		SUBCASE("At once") {
			branch_nodes_per_frame = 0;
			root->add_child(market);
			CHECK(branch_chosen_count == 2);
			CHECK(village.take_log() == "Village night, Market night, sent night 2");
		}

		SUBCASE("Spread") {
			branch_nodes_per_frame = 1;
			root->add_child(market);
			CHECK(branch_chosen_count == 2);
			for (int i = 0; i < 4; i++) {
				next_frame();
			}
			CHECK(village.take_log() == "Village night, Market night, sent night 2");
		}
	}

	SUBCASE("Leaving") {
		market->connect("tree_exiting", callable_mp_static(send_from_branch), Object::CONNECT_ONE_SHOT);

		SUBCASE("At once") {
			branch_nodes_per_frame = 0;
			leave_and_come_back(market);
			CHECK(branch_chosen_count == 2);
			CHECK(village.take_log() == "Village night, Market night, sent night 2");
		}

		SUBCASE("Spread") {
			branch_nodes_per_frame = 1;
			leave_and_come_back(market);
			CHECK(branch_chosen_count == 2);
			for (int i = 0; i < 4; i++) {
				next_frame();
			}
			CHECK(village.take_log() == "Village night, sent night 1");
		}
	}

	SUBCASE("Leaving, the parent sends in child_exiting_tree") {
		root->connect("child_exiting_tree", callable_mp_static(send_from_child), Object::CONNECT_ONE_SHOT);

		SUBCASE("At once") {
			branch_nodes_per_frame = 0;
			leave_and_come_back(market);
			CHECK(branch_chosen_count == 2);
			CHECK(village.take_log() == "Village night, Market night, sent night 2");
		}

		SUBCASE("Spread") {
			branch_nodes_per_frame = 1;
			leave_and_come_back(market);
			CHECK(branch_chosen_count == 2);
			for (int i = 0; i < 4; i++) {
				next_frame();
			}
			CHECK(village.take_log() == "Village night, sent night 1");
		}
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-14: a receiver adds, removes and frees nodes and sends itself") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village([](Node *p_node, const String &p_notification) {
		if (p_notification == "night") {
			memdelete(p_node->get_node(NodePath("Freed")));
			Node *removed = p_node->get_node(NodePath("Removed"));
			p_node->remove_child(removed);
			removed->queue_free();
			Village::current->add_receiver("Later", p_node);
			CHECK(SceneNotificationServer::get_singleton()->send_to_all(number_of("req14/bell")) == 3);
		}
	});
	village.add_receiver("Freed", village.get_root());
	village.add_receiver("Removed", village.get_root());
	village.add_receiver("Lamp", village.get_root());

	// A bell that is sent inside of night still lets every node hear night first.
	ErrorDetector errors;
	CHECK(server->send_to_all(number_of("req14/night")) == 4);
	CHECK(village.take_log() == "Village night, Village bell, Lamp night, sent night 2, Lamp bell, Later bell, sent bell 3");
	CHECK_FALSE(errors.has_error);
}

static void answer(Node *p_node, const String &p_notification) {
	if (p_notification != "bell") {
		return;
	}
	Node *other = p_node->get_parent()->get_node(NodePath(p_node->get_name() == StringName("Lamp1") ? "Lamp2" : "Lamp1"));
	SceneNotificationServer::get_singleton()->send_to_subtree(other, number_of("req15/bell"));
}

static void answer_both_others(Node *p_node, const String &p_notification) {
	if (p_notification != "bell") {
		return;
	}
	for (const char *name : { "Lamp1", "Lamp2", "Lamp3" }) {
		Node *other = p_node->get_parent()->get_node(NodePath(name));
		if (other != p_node) {
			CHECK(SceneNotificationServer::get_singleton()->send_to_subtree(other, number_of("req15/bell")) <= 1);
		}
	}
}

static void answer_all(Node *p_node, const String &p_notification) {
	if (p_notification == "bell") {
		SceneNotificationServer::get_singleton()->send_to_all(number_of("req15/bell"));
	}
}

static void send_again(int p_notification, int p_node_count) {
	SceneNotificationServer::get_singleton()->send_to_all(p_notification);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-15: notifications without end are stopped") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	CHECK(SceneNotificationServer::MAX_SEND_DEPTH == 64);
	const int bell = number_of("req15/bell");
	const String text = "\"req15/bell\" was not sent: 64 notifications are already running inside each other. Do two nodes answer each other?";
	Village village;

	SUBCASE("Two nodes answer each other") {
		Node *lamp1 = village.add_receiver("Lamp1", village.get_root(), answer);
		village.add_receiver("Lamp2", village.get_root(), answer);
		ErrorRecorder recorder;
		CHECK(server->send_to_subtree(lamp1, bell) == 1);
		CHECK(recorder.errors.count == 1);
		CHECK(recorder.errors.last == text);
		CHECK(village.log.count("Lamp1 bell") == 32);
		CHECK(village.log.count("Lamp2 bell") == 32);
		CHECK(village.log.count("sent bell 1") == 64);
	}

	// Without the stop of the whole chain this would tell about 2^64 nodes.
	SUBCASE("Three nodes answer both others") {
		Node *lamp1 = village.add_receiver("Lamp1", village.get_root(), answer_both_others);
		village.add_receiver("Lamp2", village.get_root(), answer_both_others);
		village.add_receiver("Lamp3", village.get_root(), answer_both_others);
		ErrorRecorder recorder;
		CHECK(server->send_to_subtree(lamp1, bell) == 1);
		CHECK(recorder.errors.count == 1);
		CHECK(recorder.errors.last == text);
		CHECK(village.log.count("sent bell 1") == 64);
		CHECK(village.log.size() == 128);

		// The outermost one has returned: the next chain runs, and is stopped again.
		village.log.clear();
		CHECK(server->send_to_subtree(lamp1, bell) == 1);
		CHECK(recorder.errors.count == 2);
		CHECK(village.log.size() == 128);
	}

	SUBCASE("Two nodes answer all") {
		village.add_receiver("Lamp1", village.get_root(), answer_all);
		village.add_receiver("Lamp2", village.get_root(), answer_all);
		ErrorRecorder recorder;
		CHECK(server->send_to_all(bell) == 3);
		CHECK(recorder.errors.count == 1);
		CHECK(recorder.errors.last == text);
		CHECK(village.log.count("Lamp1 bell") == 64);
		CHECK(village.log.count("Lamp2 bell") == 64);
		CHECK(village.log.count("sent bell 3") == 64);
	}

	SUBCASE("A listener of notification_sent sends again") {
		server->connect("notification_sent", callable_mp_static(send_again));
		ErrorRecorder recorder;
		CHECK(server->send_to_all(bell) == 1);
		server->disconnect("notification_sent", callable_mp_static(send_again));
		CHECK(recorder.errors.count == 1);
		CHECK(recorder.errors.last == text);
		CHECK(village.log.count("Village bell") == 64);
	}

	// The game goes on: the next one arrives.
	village.log.clear();
	CHECK(server->send_to_subtree(village.get_root(), number_of("req15/night"), 100) > 0);
	CHECK(village.log[0] == "Village night");
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-16: a paused game does not hold a sending back") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	village.add_receiver("Lamp", village.get_root());

	SceneTree::get_singleton()->set_pause(true);
	CHECK(server->send_to_all(number_of("req16/night"), 1) == 2);
	next_frame();
	next_frame();
	CHECK(village.take_log() == "Village night, Lamp night, sent night 2");
	SceneTree::get_singleton()->set_pause(false);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-17: notification_sent also comes if nobody is there") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *tree = village.add_node("Tree", village.get_root());

	ErrorDetector errors;
	CHECK(server->send_to_subtree(tree, number_of("req17/night")) == 0);
	CHECK(village.take_log() == "sent night 0");
	CHECK(server->send_to_subtree(tree, number_of("req17/night"), 100) == 0);
	CHECK(village.take_log() == "sent night 0");
	CHECK(server->send_to_group("req17/nobody", number_of("req17/night")) == 0);
	CHECK(village.take_log() == "sent night 0");
	CHECK(server->send_to_type("Resource", number_of("req17/night")) == 0);
	CHECK(village.take_log() == "sent night 0");
	CHECK_FALSE(errors.has_error);
}

#ifdef THREADS_ENABLED
template <typename F>
static void run_in_thread(F p_function) {
	Thread thread;
	thread.start([](void *p_userdata) { (*static_cast<F *>(p_userdata))(); }, &p_function);
	thread.wait_to_finish();
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-18: from a thread, the nodes hear it on the main thread") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village([](Node *p_node, const String &p_notification) {
		CHECK(Thread::is_main_thread());
	});
	Node *lamp = village.add_typed_receiver("Lamp", village.get_root(), memnew(Node2D));
	lamp->add_to_group("req18/lamps");
	const int night = number_of("req18/night");
	const int day = number_of("req18/day");
	const int rain = number_of("req18/rain");
	const int bell = number_of("req18/bell");
	int results[4] = { -1, -1, -1, -1 };
	ErrorDetector errors;

	SUBCASE("At once, in the order of the calls") {
		run_in_thread([&]() {
			results[0] = server->send_to_all(night);
			results[1] = server->send_to_group("req18/lamps", day);
			results[2] = server->send_to_subtree(lamp, rain);
			results[3] = server->send_to_type("Node2D", bell);
		});
		CHECK(village.take_log().is_empty());
		next_frame();
		CHECK(village.take_log() == "Village night, Lamp night, sent night 2, Lamp day, sent day 1, Lamp rain, sent rain 1, Lamp bell, sent bell 1");
	}

	SUBCASE("Spread") {
		run_in_thread([&]() {
			results[0] = server->send_to_subtree(lamp->get_parent(), night, 1);
			results[1] = server->send_to_group("req18/lamps", day, 1);
			results[2] = server->send_to_type("Node2D", rain, 1);
			results[3] = server->send_to_all(bell, 1);
		});
		CHECK(village.take_log().is_empty());
		next_frame();
		CHECK(village.take_log() == "Village night");
		next_frame();
		CHECK(village.take_log() == "Lamp night, sent night 2");
		next_frame();
		CHECK(village.take_log() == "Lamp day, sent day 1");
		next_frame();
		CHECK(village.take_log() == "Lamp rain, sent rain 1");
		next_frame();
		CHECK(village.take_log() == "Village bell");
		next_frame();
		CHECK(village.take_log() == "Lamp bell, sent bell 2");
	}

	SUBCASE("A thread with a queue of its own, as while loading a resource") {
		run_in_thread([&]() {
			CallQueue queue;
			MessageQueue::set_thread_singleton_override(&queue);
			results[0] = server->send_to_all(night);
			results[1] = server->send_to_group("req18/lamps", day);
			results[2] = server->send_to_subtree(lamp, rain);
			results[3] = server->send_to_type("Node2D", bell);
			queue.flush();
			MessageQueue::set_thread_singleton_override(nullptr);
		});
		CHECK(village.take_log().is_empty());
		next_frame();
		CHECK(village.take_log() == "Village night, Lamp night, sent night 2, Lamp day, sent day 1, Lamp rain, sent rain 1, Lamp bell, sent bell 1");
	}

	for (int result : results) {
		CHECK(result == 0);
	}
	next_frame();
	CHECK(village.take_log().is_empty());
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-18: the root is gone at the end of the frame") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *market = village.add_receiver("Market", village.get_root());
	const int night = number_of("req18/root/night");
	int result = -1;
	ErrorRecorder recorder;
	run_in_thread([&]() { result = server->send_to_subtree(market, night); });
	CHECK(result == 0);

	SUBCASE("Freed") {
		memdelete(market);
		next_frame();
		CHECK(recorder.errors.count == 0);
	}

	SUBCASE("Outside the scene tree") {
		village.get_root()->remove_child(market);
		next_frame();
		CHECK(recorder.errors.count == 1);
		CHECK(recorder.errors.last == "The node \"Market\" is not in the scene tree, so nothing was sent.");
		memdelete(market);
	}
	CHECK(village.take_log().is_empty());
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-18, REQ-19: wrong use in a thread gives one error") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	const int night = number_of("req18/wrong/night");
	int result = -1;
	int errors_in_thread = 1;
	String text;
	ErrorRecorder recorder;

	SUBCASE("Number") {
		run_in_thread([&]() { result = server->send_to_all(42); });
		text = "The number 42 was not given out by register_notification(), so nothing was sent.";
	}
	SUBCASE("Nodes per frame") {
		run_in_thread([&]() { result = server->send_to_type("Node", night, -5); });
		text = "nodes_per_frame is -5, but it must be 0 or more, so nothing was sent.";
	}
	SUBCASE("Root") {
		run_in_thread([&]() { result = server->send_to_subtree(NO_NODE, night); });
		text = "The root is null, so nothing was sent.";
	}
	SUBCASE("Group") {
		run_in_thread([&]() { result = server->send_to_group(StringName(), night); });
		text = "The name of the group is empty, so nothing was sent.";
	}
	SUBCASE("Type, which only the main thread can look up") {
		run_in_thread([&]() { result = server->send_to_type("Anmial", night); });
		text = "There is no class \"Anmial\". Use an engine class, a class_name or the path of a script.";
		errors_in_thread = 0;
	}

	CHECK(result == 0);
	CHECK(recorder.errors.count == errors_in_thread);
	next_frame();
	CHECK(recorder.errors.count == 1);
	CHECK(recorder.errors.last == text);
	CHECK(village.take_log().is_empty());
}
#endif // THREADS_ENABLED

static void send_day_after_night(int p_notification, int p_node_count) {
	if (short_name(p_notification) == "night") {
		SceneNotificationServer::get_singleton()->send_to_all(number_of("req17/next/day"), 1);
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-17: the next spread sending starts in notification_sent") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	village.add_receiver("Lamp", village.get_root());
	server->connect("notification_sent", callable_mp_static(send_day_after_night));

	server->send_to_all(number_of("req17/next/night"), 1);
	next_frame();
	CHECK(village.take_log() == "Village night");
	next_frame();
	CHECK(village.take_log() == "Lamp night, sent night 2, Village day");
	next_frame(); // Still the frame of that call, as only the main loop counts frames.
	CHECK(village.take_log().is_empty());
	next_frame();
	CHECK(village.take_log() == "Lamp day, sent day 2");
	server->disconnect("notification_sent", callable_mp_static(send_day_after_night));
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-19: wrong use is an error and nothing is sent") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	const int night = number_of("req19/night");
	Node *market = memnew(Node);
	market->set_name("Market");

	ErrorRecorder recorder;
	CHECK(server->send_to_all(42) == 0);
	CHECK(recorder.errors.last == "The number 42 was not given out by register_notification(), so nothing was sent.");
	CHECK(recorder.errors.last_function.ends_with("send_to_all")); // MSVC puts the class in front.
	CHECK(server->send_to_all(night, -5) == 0);
	CHECK(recorder.errors.last == "nodes_per_frame is -5, but it must be 0 or more, so nothing was sent.");
	CHECK(server->send_to_subtree(NO_NODE, night) == 0);
	CHECK(recorder.errors.last == "The root is null, so nothing was sent.");
	CHECK(server->send_to_subtree(market, night) == 0);
	CHECK(recorder.errors.last == "The node \"Market\" is not in the scene tree, so nothing was sent.");
	CHECK(server->send_to_subtree(village.get_root(), 42) == 0);
	CHECK(recorder.errors.last_function.ends_with("send_to_subtree"));
	CHECK(server->send_to_subtree(village.get_root(), night, -5) == 0);
	CHECK(recorder.errors.count == 6);
	CHECK(village.take_log().is_empty());
	memdelete(market);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-19: an empty group and an unknown class are an error") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	const int night = number_of("req19/target/night");
	const Ref<Script> lamp = memnew(PathScript("res://req19_lamp.gd"));
	village.add_typed_receiver("Lamp", village.get_root(), memnew(Node), lamp);

	ErrorRecorder recorder;
	CHECK(server->send_to_group(StringName(), night) == 0);
	CHECK(recorder.errors.last == "The name of the group is empty, so nothing was sent.");
	CHECK(recorder.errors.last_function.ends_with("send_to_group"));
	CHECK(server->send_to_group("req19/lamps", 42) == 0);
	CHECK(recorder.errors.last_function.ends_with("send_to_group"));
	CHECK(recorder.errors.count == 2);

	int error_count = 2;
	for (const String type : { "", "Anmial", "req19_lamp.gd", "uid://req19", "res://req19_missing.gd" }) {
		INFO(type);
		CHECK(server->send_to_type(type, night) == 0);
		CHECK(recorder.errors.count == ++error_count);
		CHECK(recorder.errors.last == vformat("There is no class \"%s\". Use an engine class, a class_name or the path of a script.", type));
		CHECK(recorder.errors.last_function.ends_with("send_to_type"));
	}
	CHECK(village.take_log().is_empty());
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-19: the path of a resource that is not a script is an error, loaded or not") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	const int night = number_of("req19/path/night");
	const Ref<Resource> loaded = memnew(Resource);
	loaded->set_path("res://req19_level.tscn");
	const String unloaded_path = "user://test_req19_village.tres";
	REQUIRE(ResourceSaver::save(memnew(Resource), unloaded_path) == OK);
	REQUIRE_FALSE(ResourceCache::has(unloaded_path));
	// As in an exported game: the file is only there under another name, and a ".remap" file points to it.
	const String remapped_path = "user://test_req19_shop.tres";
	const String remap_target = "user://test_req19_shop.res";
	REQUIRE(ResourceSaver::save(memnew(Resource), remap_target) == OK);
	write_file(remapped_path + ".remap", vformat("[remap]\n\npath=\"%s\"\n", remap_target));

	ErrorRecorder recorder;
	int error_count = 0;
	for (const String &path : { loaded->get_path(), unloaded_path, remapped_path }) {
		INFO(path);
		CHECK(server->send_to_type(path, night) == 0);
		CHECK(recorder.errors.count == ++error_count);
		CHECK(recorder.errors.last == vformat("There is no class \"%s\". Use an engine class, a class_name or the path of a script.", path));
	}
	CHECK(village.take_log().is_empty());
	DirAccess::remove_absolute(unloaded_path);
	DirAccess::remove_absolute(remapped_path + ".remap");
	DirAccess::remove_absolute(remap_target);
}

#ifdef MODULE_GDSCRIPT_ENABLED
TEST_CASE("[SceneTree][SceneNotificationServer] REQ-8: the path of a script that is not loaded is known") {
	Village village;
	const int night = number_of("req8/path/night");
	const String path = "user://test_req8_lamp.gd";
	write_file(path, "extends Node\n");
	REQUIRE_FALSE(ResourceCache::has(path));

	ErrorRecorder recorder;
	CHECK(SceneNotificationServer::get_singleton()->send_to_type(path, night) == 0);
	CHECK(recorder.errors.count == 0);
	CHECK(village.take_log() == "sent night 0");
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-8: the path of a remapped script that is not loaded is known") {
	Village village;
	const int night = number_of("req8/remap/night");
	const String path = "user://test_req8_shop.tres";
	const String remap_target = "user://test_req8_shop.res";
	{
		const Ref<GDScript> script = memnew(GDScript);
		script->set_source_code("extends Node\n");
		REQUIRE(ResourceSaver::save(script, remap_target) == OK);
	}
	write_file(path + ".remap", vformat("[remap]\n\npath=\"%s\"\n", remap_target));
	REQUIRE_FALSE(ResourceCache::has(path));
	REQUIRE_FALSE(ResourceCache::has(remap_target));

	ErrorRecorder recorder;
	CHECK(SceneNotificationServer::get_singleton()->send_to_type(path, night) == 0);
	CHECK(recorder.errors.count == 0);
	CHECK(village.take_log() == "sent night 0");
	DirAccess::remove_absolute(path + ".remap");
	DirAccess::remove_absolute(remap_target);
}
#endif // MODULE_GDSCRIPT_ENABLED

TEST_CASE("[SceneNotificationServer] REQ-19: without a SceneTree nothing is sent") {
	REQUIRE(SceneTree::get_singleton() == nullptr);

	ErrorRecorder recorder;
	CHECK(SceneNotificationServer::get_singleton()->send_to_all(number_of("req19/night")) == 0);
	CHECK(recorder.errors.count == 1);
	CHECK(recorder.errors.last == "The game runs without a SceneTree, so nothing was sent.");
}

TEST_CASE("[SceneTree][SceneNotificationServer] A running sending ends with the scene tree") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	village.add_receiver("Lamp", village.get_root());

	server->send_to_all(number_of("end/night"), 1);
	SceneTree::get_singleton()->finalize();
	server->process();
	server->process();
	CHECK(village.take_log() == "Village night");
}

#ifdef DEBUG_ENABLED
// The places of the values in a record.
enum {
	RECORD_TIME,
	RECORD_ID,
	RECORD_NAME,
	RECORD_TARGET,
	RECORD_NODES,
	RECORD_CLASSES,
	RECORD_CHOSEN,
	RECORD_REACHED,
	RECORD_FRAMES,
	RECORD_MAX,
};

// Sends what the button Record of the editor sends. Returns whether the game accepts it.
static bool send_to_capture(const String &p_message, const Array &p_arguments) {
	bool captured = false;
	CHECK(EngineDebugger::get_singleton()->capture_parse("scene_notification_server", p_message, p_arguments, captured) == OK);
	return captured;
}

static void set_record(bool p_enabled) {
	CHECK(send_to_capture("record", { p_enabled }));
}

// Stands for the connection to the editor and keeps the records that arrive there. Record goes off with it.
class FakeDebugger final : public EngineDebugger {
public:
	LocalVector<Array> records;
	int batch_count = 0;
	int largest_batch_bytes = 0;

	void send_message(const String &p_msg, const Array &p_data) override {
		if (p_msg == "scene_notification_server:batch") {
			int bytes = 0;
			CHECK(encode_variant(p_data, nullptr, bytes) == OK);
			largest_batch_bytes = MAX(largest_batch_bytes, bytes);
			batch_count++;
			for (const Variant &record : p_data) {
				records.push_back(record);
			}
		}
	}
	void send_error(const String &p_func, const String &p_file, int p_line, const String &p_err, const String &p_descr, bool p_editor_notify, ErrorHandlerType p_type) override {}
	void debug(bool p_can_continue = true, bool p_is_error_breakpoint = false) override {}

	// Does not wait for the end of the frame.
	LocalVector<Array> &get_records() {
		SceneNotificationServer::get_singleton()->flush_records();
		return records;
	}

	// The records since the last call, each as "name: nodes (reached of chosen, frames)".
	String take_records() {
		PackedStringArray texts;
		for (const Array &record : get_records()) {
			String text = String(record[RECORD_NAME]).get_file() + ":";
			for (const String &node : PackedStringArray(record[RECORD_NODES])) {
				text += " " + node.get_file();
			}
			texts.push_back(text + vformat(" (%d of %d, %d)", record[RECORD_REACHED], record[RECORD_CHOSEN], record[RECORD_FRAMES]));
		}
		records.clear();
		return String(", ").join(texts);
	}

	FakeDebugger(bool p_record = true) {
		singleton = this;
		script_debugger = memnew(ScriptDebugger);
		if (p_record) {
			set_record(true);
		}
	}
	~FakeDebugger() {
		set_record(false);
	}
};

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-21: without Record there are no records") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	village.add_receiver("Lamp", village.get_root());
	const int night = number_of("record/off/night");
	FakeDebugger debugger(false);

	SUBCASE("Never switched on") {
		server->send_to_all(night);
		server->send_to_all(night, 1);
		next_frame();
		next_frame();
		CHECK(village.take_log() == "Village night, Lamp night, sent night 2, Village night, Lamp night, sent night 2");
	}

	SUBCASE("Wrong messages do not switch it on") {
		CHECK_FALSE(send_to_capture("record", Array()));
		CHECK_FALSE(send_to_capture("record", { 1 }));
		CHECK_FALSE(send_to_capture("record", { true, true }));
		CHECK_FALSE(send_to_capture("other", { true }));
		server->send_to_all(night);
	}
	CHECK(debugger.get_records().is_empty());
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-20: a record has the values of the data model") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *market = village.add_node("Market", village.get_root());
	village.add_typed_receiver("Lamp1", market, memnew(PointLight2D));
	village.add_typed_receiver("Sign", market, memnew(Marker2D));
	for (int i = 2; i <= 310; i++) {
		village.add_receiver("Lamp" + itos(i), market);
	}
	const int night = number_of("record/village/night");
	FakeDebugger debugger;

	const uint64_t before = OS::get_singleton()->get_ticks_usec();
	CHECK(server->send_to_all(night, 100) == 312);
	const uint64_t after = OS::get_singleton()->get_ticks_usec();
	next_frame();
	next_frame();
	REQUIRE(debugger.get_records().size() == 2);

	const Array record = debugger.get_records()[1];
	const Variant::Type types[RECORD_MAX] = { Variant::INT, Variant::INT, Variant::STRING_NAME, Variant::STRING, Variant::PACKED_STRING_ARRAY, Variant::PACKED_STRING_ARRAY, Variant::INT, Variant::INT, Variant::INT };
	REQUIRE(record.size() == RECORD_MAX);
	for (int i = 0; i < RECORD_MAX; i++) {
		INFO(i);
		CHECK(record[i].get_type() == types[i]);
	}
	CHECK(uint64_t(record[RECORD_TIME]) >= before);
	CHECK(uint64_t(record[RECORD_TIME]) <= after);
	CHECK(uint64_t(record[RECORD_ID]) > 0);
	CHECK(record[RECORD_NAME] == Variant(StringName("record/village/night")));
	CHECK(record[RECORD_TARGET] == Variant("all"));
	CHECK(int(record[RECORD_CHOSEN]) == 312);
	CHECK(int(record[RECORD_REACHED]) == 200);
	CHECK(int(record[RECORD_FRAMES]) == 2);

	const PackedStringArray nodes = record[RECORD_NODES];
	const PackedStringArray classes = record[RECORD_CLASSES];
	REQUIRE(nodes.size() == 200);
	REQUIRE(classes.size() == 200);
	CHECK(nodes[0] == "/root/Village");
	CHECK(classes[0] == "Node");
	CHECK(nodes[1] == "/root/Village/Market/Lamp1");
	CHECK(classes[1] == "PointLight2D");
	CHECK(nodes[2] == "/root/Village/Market/Sign");
	CHECK(classes[2] == "Marker2D");
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-20: a record names the target") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *market = village.add_node("Market", village.get_root());
	const Ref<Script> lamp = memnew(PathScript("res://record_lamp.gd"));
	village.add_typed_receiver("Lamp", market, memnew(Marker2D), lamp)->add_to_group("shops");
	const int night = number_of("record/target/night");
	FakeDebugger debugger;

	server->send_to_all(night);
	server->send_to_subtree(market, night);
	server->send_to_group("shops", night);
	server->send_to_type("Marker2D", night);
	// The text of the call, also for a script.
	ScriptServer::add_global_class("RecordLamp", "Node", "RecordLanguage", "res://record_lamp.gd", false, false);
	server->send_to_type("RecordLamp", night);
	ScriptServer::remove_global_class("RecordLamp");
	server->send_to_type("res://record_lamp.gd", night);

	const String targets[] = { "all", "subtree /root/Village/Market", "group shops", "type Marker2D", "type RecordLamp", "type res://record_lamp.gd" };
	REQUIRE(debugger.get_records().size() == 6);
	for (int i = 0; i < 6; i++) {
		CHECK(debugger.get_records()[i][RECORD_TARGET] == Variant(targets[i]));
		CHECK(int(debugger.get_records()[i][RECORD_REACHED]) == (i == 0 ? 2 : 1));
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-21: a sending without nodes has a record, wrong use has none") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	const int night = number_of("record/nobody/night");
	FakeDebugger debugger;

	server->send_to_group("record/nobody", night);
	CHECK(debugger.take_records() == "night: (0 of 0, 1)");
	server->send_to_group("record/nobody", night, 10);
	CHECK(debugger.take_records() == "night: (0 of 0, 1)");

	ErrorRecorder recorder;
	server->send_to_all(42);
	server->send_to_all(night, -5);
	server->send_to_subtree(NO_NODE, night);
	server->send_to_group(StringName(), night);
	server->send_to_type("Anmial", night);
	CHECK(recorder.errors.count == 5);
	CHECK(debugger.get_records().is_empty());
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-21: 201 nodes, 200 are listed and all are counted") {
	Village village;
	for (int i = 1; i <= 200; i++) {
		village.add_receiver("Lamp" + itos(i), village.get_root());
	}
	FakeDebugger debugger;

	CHECK(SceneNotificationServer::get_singleton()->send_to_all(number_of("record/many/night")) == 201);
	REQUIRE(debugger.get_records().size() == 1);
	const Array record = debugger.get_records()[0];
	const PackedStringArray nodes = record[RECORD_NODES];
	REQUIRE(nodes.size() == 200);
	CHECK(nodes[199] == "/root/Village/Lamp199");
	CHECK(PackedStringArray(record[RECORD_CLASSES]).size() == 200);
	CHECK(int(record[RECORD_CHOSEN]) == 201);
	CHECK(int(record[RECORD_REACHED]) == 201);
	CHECK(int(record[RECORD_FRAMES]) == 1);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-20: a spread sending has one record per frame") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	for (int i = 1; i <= 4; i++) {
		village.add_receiver("Lamp" + itos(i), village.get_root());
	}
	const int night = number_of("record/spread/night");
	FakeDebugger debugger;

	SUBCASE("The last frame has fewer nodes") {
		server->send_to_all(night, 2);
		CHECK(debugger.get_records().size() == 1);
		next_frame(); // The frame of the call: its nodes are told already.
		CHECK(debugger.get_records().size() == 1);
		next_frame();
		CHECK(debugger.get_records().size() == 2);
		next_frame();
		next_frame();
		REQUIRE(debugger.get_records().size() == 3);
		for (const Array &record : debugger.get_records()) {
			CHECK(record[RECORD_ID] == debugger.get_records()[0][RECORD_ID]);
			CHECK(record[RECORD_TIME] == debugger.get_records()[0][RECORD_TIME]);
		}
		CHECK(debugger.take_records() == "night: Village Lamp1 (2 of 5, 1), night: Village Lamp1 Lamp2 Lamp3 (4 of 5, 2), night: Village Lamp1 Lamp2 Lamp3 Lamp4 (5 of 5, 3)");
	}

	SUBCASE("The last frame is full") {
		memdelete(village.get_root()->get_node(NodePath("Lamp4")));
		server->send_to_all(night, 2);
		for (int i = 0; i < 4; i++) {
			next_frame();
		}
		CHECK(debugger.take_records() == "night: Village Lamp1 (2 of 4, 1), night: Village Lamp1 Lamp2 Lamp3 (4 of 4, 2)");
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-20: the record of a sending that waits for an older one") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	village.add_receiver("Lamp1", village.get_root());
	const int night = number_of("record/wait/night");
	const int rain = number_of("record/wait/rain");
	FakeDebugger debugger;

	SUBCASE("It gets its turn") {
		village.add_receiver("Lamp2", village.get_root());
		server->send_to_all(night, 2);
		server->send_to_all(rain, 2);
		CHECK(debugger.take_records() == "night: Village Lamp1 (2 of 3, 1), rain: (0 of 3, 0)");
		next_frame();
		CHECK(debugger.get_records().is_empty());
		next_frame();
		CHECK(debugger.take_records() == "night: Village Lamp1 Lamp2 (3 of 3, 2)");
		next_frame();
		CHECK(debugger.take_records() == "rain: Village Lamp1 (2 of 3, 1)");
		next_frame();
		CHECK(debugger.take_records() == "rain: Village Lamp1 Lamp2 (3 of 3, 2)");
	}

	SUBCASE("A newer sending at once tells its nodes early") {
		server->send_to_all(night, 1);
		server->send_to_all(rain, 1);
		CHECK(debugger.take_records() == "night: Village (1 of 2, 1), rain: (0 of 2, 0)");
		server->send_to_all(number_of("record/wait/day"));
		CHECK(debugger.take_records() == "night: Village Lamp1 (2 of 2, 1), rain: Village Lamp1 (2 of 2, 1), day: Village Lamp1 (2 of 2, 1)");
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-20: a record lists the nodes that got it, not the chosen ones") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *first = village.add_receiver("First", village.get_root(), [](Node *p_node, const String &p_notification) {
		if (p_notification == "day") {
			memdelete(p_node);
		}
	});
	village.add_receiver("Lamp", village.get_root());
	FakeDebugger debugger;

	SUBCASE("Freed before its turn") {
		server->send_to_all(number_of("record/told/night"), 1);
		memdelete(first);
		next_frame();
		next_frame();
		CHECK(debugger.take_records() == "night: Village (1 of 3, 1), night: Village Lamp (2 of 3, 2)");
	}

	SUBCASE("It frees itself") {
		server->send_to_all(number_of("record/told/day"));
		CHECK(debugger.take_records() == "day: Village First Lamp (3 of 3, 1)");
	}

	SUBCASE("It frees itself when a newer sending tells it early") {
		server->send_to_all(number_of("record/told/day"), 1);
		server->send_to_all(number_of("record/told/rain"));
		CHECK(debugger.take_records() == "day: Village (1 of 3, 1), day: Village First Lamp (3 of 3, 1), rain: Village Lamp (2 of 3, 1)");
	}
}

static void ring_at_night(Node *p_node, const String &p_notification) {
	if (p_notification == "night") {
		SceneNotificationServer::get_singleton()->send_to_all(number_of("record/inside/bell"));
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-20: a sending inside another one has a record of its own") {
	Village village;
	Node *market = village.add_receiver("Market", village.get_root());
	Node *lamp = village.add_receiver("Lamp", market);
	const int night = number_of("record/inside/night");
	FakeDebugger debugger;

	SUBCASE("Other nodes still wait: the outer one ends first") {
		market->set_script_instance(memnew(ReceiverScriptInstance(market, ring_at_night)));
		SceneNotificationServer::get_singleton()->send_to_all(night);
		REQUIRE(debugger.get_records().size() == 2);
		CHECK(uint64_t(debugger.get_records()[0][RECORD_ID]) + 1 == uint64_t(debugger.get_records()[1][RECORD_ID]));
		CHECK(debugger.take_records() == "night: Village Market Lamp (3 of 3, 1), bell: Village Market Lamp (3 of 3, 1)");
	}

	SUBCASE("The last node sends: the inner one ends first") {
		lamp->set_script_instance(memnew(ReceiverScriptInstance(lamp, ring_at_night)));
		SceneNotificationServer::get_singleton()->send_to_all(night);
		REQUIRE(debugger.get_records().size() == 2);
		CHECK(uint64_t(debugger.get_records()[0][RECORD_ID]) == uint64_t(debugger.get_records()[1][RECORD_ID]) + 1);
		CHECK(debugger.take_records() == "bell: Village Market Lamp (3 of 3, 1), night: Village Market Lamp (3 of 3, 1)");
	}
}

static void stop_recording(int p_notification, int p_node_count) {
	set_record(false);
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-20: Record can be switched at any time") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	const int night = number_of("record/switch/night");
	FakeDebugger debugger;

	SUBCASE("While a sending spreads") {
		village.add_receiver("Lamp1", village.get_root());
		village.add_receiver("Lamp2", village.get_root());
		server->send_to_all(night, 1);
		CHECK(debugger.take_records() == "night: Village (1 of 3, 1)");
		set_record(true); // Changes nothing.
		next_frame();
		next_frame();
		CHECK(debugger.take_records() == "night: Village Lamp1 (2 of 3, 2)");
		set_record(false);
		set_record(true); // The running sending is from before Record.
		next_frame();
		CHECK(village.take_log() == "Village night, Lamp1 night, Lamp2 night, sent night 3");
		CHECK(debugger.get_records().is_empty());
		server->send_to_all(night);
		CHECK(debugger.take_records() == "night: Village Lamp1 Lamp2 (3 of 3, 1)");
	}

	SUBCASE("A receiver switches it off") {
		village.add_receiver("Lamp1", village.get_root(), [](Node *p_node, const String &p_notification) {
			set_record(false);
		});
		village.add_receiver("Lamp2", village.get_root());
		server->send_to_all(night);
		server->send_to_all(night);
		CHECK(debugger.get_records().is_empty());
	}

	SUBCASE("A receiver switches it off and on") {
		village.add_receiver("Lamp1", village.get_root(), [](Node *p_node, const String &p_notification) {
			set_record(false);
			set_record(true);
		});
		village.add_receiver("Lamp2", village.get_root());
		server->send_to_all(night, 2);
		next_frame();
		next_frame();
		CHECK(village.take_log() == "Village night, Lamp1 night, Lamp2 night, sent night 3");
		CHECK(debugger.get_records().is_empty());
	}

	SUBCASE("A listener of notification_sent switches it off") {
		server->connect("notification_sent", callable_mp_static(stop_recording));
		server->send_to_all(night);
		server->send_to_all(night);
		server->disconnect("notification_sent", callable_mp_static(stop_recording));
		CHECK(debugger.take_records() == "night: Village (1 of 1, 1)");
	}

	SUBCASE("The end of the scene tree switches it off, the capture stays") {
		server->send_to_all(night);
		CHECK(debugger.take_records() == "night: Village (1 of 1, 1)");
		server->drop_sendings();
		server->send_to_all(night);
		CHECK(debugger.get_records().is_empty());
		set_record(true);
		server->send_to_all(night);
		CHECK(debugger.take_records() == "night: Village (1 of 1, 1)");
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-21: 200 sendings per frame have a record, the newest other one shows the gap") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	Node *market = village.add_receiver("Market", village.get_root());
	village.add_receiver("Lamp1", market);
	village.add_receiver("Lamp2", market);
	Node *bird = village.add_receiver("Bird", village.get_root());
	const int night = number_of("record/limit/night");
	const int bell = number_of("record/limit/bell");
	FakeDebugger debugger;

	SUBCASE("205 sendings") {
		server->send_to_subtree(market, night, 1);
		for (int i = 0; i < 204; i++) {
			server->send_to_subtree(bird, bell);
		}
		CHECK(debugger.records.is_empty());

		next_frame(); // The nodes of the spread one were told in the call.
		CHECK(debugger.batch_count == 1);
		REQUIRE(debugger.records.size() == 201);
		const uint64_t first_id = debugger.records[0][RECORD_ID];
		for (uint64_t i = 0; i < 200; i++) {
			CHECK(uint64_t(debugger.records[i][RECORD_ID]) == first_id + i);
		}
		const Array left_out = debugger.records[200];
		CHECK(uint64_t(left_out[RECORD_ID]) == first_id + 204); // 205 IDs, 201 of them arrived: 4 are missing.
		CHECK(left_out[RECORD_TARGET] == Variant("subtree /root/Village/Bird"));
		CHECK(PackedStringArray(left_out[RECORD_CLASSES]).is_empty());
		CHECK(int(left_out[RECORD_REACHED]) == 1);
		debugger.records.clear();

		server->send_to_subtree(bird, bell);
		REQUIRE(debugger.get_records().size() == 1);
		CHECK(uint64_t(debugger.records[0][RECORD_ID]) == first_id + 205);
		CHECK(debugger.take_records() == "bell: Bird (1 of 1, 1)");
		next_frame();
		CHECK(debugger.take_records() == "night: Market Lamp1 (2 of 3, 2)");
		next_frame(); // Also ends it: all subcases share one scene tree.
		CHECK(debugger.take_records() == "night: Market Lamp1 Lamp2 (3 of 3, 3)");
	}

	SUBCASE("The newest one is spread") {
		for (int i = 0; i < 200; i++) {
			server->send_to_subtree(bird, bell);
		}
		server->send_to_subtree(market, night, 2);
		next_frame();
		CHECK(debugger.records.size() == 200); // Its numbers are not final yet.
		debugger.records.clear();
		next_frame();
		CHECK(village.log.has("sent night 3"));
		CHECK(debugger.take_records() == "night: (3 of 3, 2)");
		next_frame();
		CHECK(debugger.records.is_empty());
	}

	SUBCASE("Record off forgets it") {
		for (int i = 0; i < 201; i++) {
			server->send_to_subtree(bird, bell);
		}
		set_record(false);
		CHECK(debugger.records.size() == 200);
		set_record(true);
		next_frame();
		CHECK(debugger.records.size() == 200);
	}
}

TEST_CASE("[SceneTree][SceneNotificationServer] REQ-21: the records of a frame are one message, split only if it is too large") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	const int night = number_of("record/batch/night");
	FakeDebugger debugger;

	SUBCASE("One message") {
		for (int i = 0; i < 100; i++) {
			server->send_to_all(night);
		}
		CHECK(debugger.batch_count == 0);
		next_frame();
		CHECK(debugger.batch_count == 1);
		CHECK(debugger.records.size() == 100);
		next_frame(); // Nothing to send.
		CHECK(debugger.batch_count == 1);
	}

	SUBCASE("10 MB of paths") {
		village.add_receiver(String("L").repeat(100000), village.get_root());
		for (int i = 0; i < 100; i++) {
			server->send_to_all(night);
		}
		next_frame();
		CHECK(debugger.batch_count == 3);
		CHECK(debugger.largest_batch_bytes < 8 * 1024 * 1024 - 1024); // What RemoteDebuggerPeerTCP can send, with room for the name of the message.
		REQUIRE(debugger.records.size() == 100);
		for (uint32_t i = 1; i < 100; i++) {
			CHECK(uint64_t(debugger.records[i][RECORD_ID]) == uint64_t(debugger.records[i - 1][RECORD_ID]) + 1);
		}
	}
}

#ifdef THREADS_ENABLED
TEST_CASE("[SceneTree][SceneNotificationServer] REQ-18, REQ-20: a sending from a thread has one record") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	Village village;
	const int night = number_of("record/thread/night");
	FakeDebugger debugger;

	run_in_thread([&]() { server->send_to_subtree(village.get_root(), night); });
	CHECK(debugger.get_records().is_empty());
	next_frame();
	REQUIRE(debugger.get_records().size() == 1);
	CHECK(debugger.get_records()[0][RECORD_TARGET] == Variant("subtree /root/Village"));
	CHECK(debugger.take_records() == "night: Village (1 of 1, 1)");
}
#endif // THREADS_ENABLED
#endif // DEBUG_ENABLED

} // namespace TestSceneNotificationServer
