/**************************************************************************/
/*  scene_notification_server.cpp                                         */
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

#include "scene_notification_server.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/script_instance.h"
#include "core/object/script_language.h"
#include "core/os/thread.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

#ifdef DEBUG_ENABLED
#include "core/debugger/engine_debugger.h"
#include "core/io/marshalls.h"
#include "core/os/os.h"
#endif // DEBUG_ENABLED

SceneNotificationServer *SceneNotificationServer::singleton = nullptr;

SceneNotificationServer *SceneNotificationServer::get_singleton() {
	return singleton;
}

int SceneNotificationServer::register_notification(const StringName &p_name) {
	// Checked before the lock: error handlers may call back into this server.
	ERR_FAIL_COND_V_MSG(p_name.is_empty(), -1, "A notification needs a name, for example \"village/night\".");

	RWLockWrite write_lock(names_lock);
	const int32_t *known = notification_names.numbers.getptr(p_name);
	if (known) {
		return *known;
	}
	const int32_t number = FIRST_NOTIFICATION + (int32_t)notification_names.names.size();
	notification_names.names.push_back(p_name);
	notification_names.numbers.insert(p_name, number);
	return number;
}

bool SceneNotificationServer::has_notification(const StringName &p_name) const {
	RWLockRead read_lock(names_lock);
	return notification_names.numbers.has(p_name);
}

StringName SceneNotificationServer::get_notification_name(int p_notification) const {
	// Compared before subtracting: a very negative number would overflow.
	if (p_notification < FIRST_NOTIFICATION) {
		return StringName();
	}
	const uint32_t place = p_notification - FIRST_NOTIFICATION;
	RWLockRead read_lock(names_lock);
	return place < notification_names.names.size() ? notification_names.names[place] : StringName();
}

Node *SceneNotificationServer::_get_waiting_node(ObjectID p_node) {
	Node *node = ObjectDB::get_instance<Node>(p_node);
	return node && node->is_inside_tree() ? node : nullptr;
}

SceneNotificationServer::SceneNotificationType::SceneNotificationType(const String &p_type) :
		name(p_type), script_path(ScriptServer::is_global_class(name) ? ScriptServer::get_global_class_path(p_type) : p_type) {
}

bool SceneNotificationServer::SceneNotificationType::is_known() const {
	if (ClassDB::class_exists(name) || ScriptServer::is_global_class(name)) {
		return true;
	}
	// Only full paths: the loader also finds "lamp.gd", but the path of a script never looks like that.
	if (!script_path.begins_with("res://") && !script_path.begins_with("user://")) {
		return false;
	}
	// ResourceLoader::exists() alone is not enough: it ignores the type of cached resources and of ".tres" and ".res" files.
	const Ref<Resource> cached = ResourceCache::get_ref(script_path);
	if (cached.is_valid()) {
		return Object::cast_to<Script>(*cached) != nullptr;
	}
	return ResourceLoader::exists(script_path, "Script") && ClassDB::is_parent_class(ResourceLoader::get_resource_type(ResourceLoader::path_remap(script_path)), "Script");
}

bool SceneNotificationServer::SceneNotificationType::matches(const Node *p_node) const {
	if (p_node->is_class(name)) {
		return true;
	}
	const ScriptInstance *instance = p_node->get_script_instance();
	Ref<Script> script = instance ? instance->get_script() : nullptr;
	while (script.is_valid()) {
		if (script->get_path() == script_path) {
			return true;
		}
		script = script->get_base_script();
	}
	return false;
}

void SceneNotificationServer::_add_if_reacts(const Node *p_node, LocalVector<ObjectID> &r_nodes) {
	// Asked on the instance: Script::has_method() does not know the methods of base scripts.
	const ScriptInstance *script = p_node->get_script_instance();
	bool reacts = script && !script->is_placeholder() && script->has_method(SNAME("_notification"));
	if (!reacts) {
		reacts = ClassDB::is_gdextension(p_node->get_class_name());
#ifdef TOOLS_ENABLED
		reacts = reacts && !p_node->is_extension_placeholder();
#endif // TOOLS_ENABLED
	}
	if (reacts) {
		r_nodes.push_back(p_node->get_instance_id());
	}
}

void SceneNotificationServer::_add_receivers(Node *p_node, LocalVector<ObjectID> &r_nodes, const SceneNotificationType *p_type) {
	if (!p_node->is_inside_tree()) {
		return; // Its parent is entering or leaving the tree right now: children enter after it and leave before it.
	}
	if (!p_type || p_type->matches(p_node)) {
		_add_if_reacts(p_node, r_nodes);
	}
	const int child_count = p_node->get_child_count();
	for (int i = 0; i < child_count; i++) {
		_add_receivers(p_node->get_child(i), r_nodes, p_type);
	}
}

// Prints the error itself instead of ERR_FAIL_*, so that the debugger shows the public function `p_function`.
bool SceneNotificationServer::_can_send(const char *p_function, int p_notification, int p_nodes_per_frame) {
	const StringName sent_name = get_notification_name(p_notification);
	const bool on_main_thread = Thread::is_main_thread();
	const SceneTree *tree = on_main_thread ? SceneTree::get_singleton() : nullptr;
	String error;
	if (sent_name.is_empty()) {
		error = vformat("The number %d was not given out by register_notification(), so nothing was sent.", p_notification);
	} else if (p_nodes_per_frame < 0) {
		error = vformat("nodes_per_frame is %d, but it must be 0 or more, so nothing was sent.", p_nodes_per_frame);
	} else if (!on_main_thread) {
		return true; // The call that is queued for the main thread checks the rest.
	} else if (!tree || !tree->get_root() || !tree->get_root()->is_inside_tree()) {
		error = "The game runs without a SceneTree, so nothing was sent.";
	} else if (chain_stopped) {
		return false; // One error for the whole chain. The depth alone does not end it: with two answers per node, each level doubles the calls.
	} else if (send_depth >= MAX_SEND_DEPTH) {
		chain_stopped = true;
		error = vformat("\"%s\" was not sent: %d notifications are already running inside each other. Do two nodes answer each other?", sent_name, MAX_SEND_DEPTH);
	} else {
		return true;
	}
	_err_print_error(p_function, __FILE__, __LINE__, "Method/function failed. Returning: 0", error);
	return false;
}

int SceneNotificationServer::send_to_all(int p_notification, int p_nodes_per_frame) {
	if (!_can_send(FUNCTION_STR, p_notification, p_nodes_per_frame)) {
		return 0;
	}
	if (!Thread::is_main_thread()) {
		MessageQueue::get_main_singleton()->push_callable(callable_mp(this, &SceneNotificationServer::send_to_all), p_notification, p_nodes_per_frame);
		return 0;
	}
	LocalVector<ObjectID> nodes;
	_add_receivers(SceneTree::get_singleton()->get_root(), nodes);
	return _send(std::move(nodes), p_notification, p_nodes_per_frame, _is_recording() ? String("all") : String());
}

int SceneNotificationServer::send_to_subtree(RequiredParam<Node> p_root, int p_notification, int p_nodes_per_frame) {
	if (!_can_send(FUNCTION_STR, p_notification, p_nodes_per_frame)) {
		return 0;
	}
	EXTRACT_PARAM_OR_FAIL_V_MSG(root, p_root, 0, "The root is null, so nothing was sent.");
	if (!Thread::is_main_thread()) {
		// Only the ID: the root may be freed before the end of the frame.
		MessageQueue::get_main_singleton()->push_callable(callable_mp(this, &SceneNotificationServer::_send_to_subtree_from_thread), uint64_t(root->get_instance_id()), p_notification, p_nodes_per_frame);
		return 0;
	}
	ERR_FAIL_COND_V_MSG(!root->is_inside_tree(), 0, vformat("The node \"%s\" is not in the scene tree, so nothing was sent.", root->get_name()));
	LocalVector<ObjectID> nodes;
	_add_receivers(root, nodes);
	return _send(std::move(nodes), p_notification, p_nodes_per_frame, _is_recording() ? "subtree " + String(root->get_path()) : String());
}

void SceneNotificationServer::_send_to_subtree_from_thread(uint64_t p_root_id, int p_notification, int p_nodes_per_frame) {
	Node *root = ObjectDB::get_instance<Node>(ObjectID(p_root_id));
	if (root) {
		send_to_subtree(root, p_notification, p_nodes_per_frame);
	}
}

int SceneNotificationServer::send_to_group(const StringName &p_group, int p_notification, int p_nodes_per_frame) {
	if (!_can_send(FUNCTION_STR, p_notification, p_nodes_per_frame)) {
		return 0;
	}
	ERR_FAIL_COND_V_MSG(p_group.is_empty(), 0, "The name of the group is empty, so nothing was sent.");
	if (!Thread::is_main_thread()) {
		MessageQueue::get_main_singleton()->push_callable(callable_mp(this, &SceneNotificationServer::send_to_group), p_group, p_notification, p_nodes_per_frame);
		return 0;
	}
	LocalVector<ObjectID> nodes;
	for (const Node *node : SceneTree::get_singleton()->get_nodes_in_group(p_group)) { // In the order of the scene tree.
		_add_if_reacts(node, nodes);
	}
	return _send(std::move(nodes), p_notification, p_nodes_per_frame, _is_recording() ? "group " + String(p_group) : String());
}

int SceneNotificationServer::send_to_type(const String &p_type, int p_notification, int p_nodes_per_frame) {
	if (!_can_send(FUNCTION_STR, p_notification, p_nodes_per_frame)) {
		return 0;
	}
	if (!Thread::is_main_thread()) {
		MessageQueue::get_main_singleton()->push_callable(callable_mp(this, &SceneNotificationServer::send_to_type), p_type, p_notification, p_nodes_per_frame);
		return 0;
	}
	const SceneNotificationType type(p_type);
	ERR_FAIL_COND_V_MSG(!type.is_known(), 0, vformat("There is no class \"%s\". Use an engine class, a class_name or the path of a script.", p_type));
	LocalVector<ObjectID> nodes;
	_add_receivers(SceneTree::get_singleton()->get_root(), nodes, &type);
	return _send(std::move(nodes), p_notification, p_nodes_per_frame, _is_recording() ? "type " + p_type : String());
}

int SceneNotificationServer::_send(LocalVector<ObjectID> &&p_nodes, int p_notification, int p_nodes_per_frame, const String &p_target_text) {
	const int chosen_count = p_nodes.size();

	// Spread sendings run one after another. One without nodes has nothing to wait for.
	bool waits = false;
	if (p_nodes_per_frame > 0 && chosen_count > 0) {
		for (const SceneNotificationSending &sending : sendings) {
			waits = waits || sending.nodes_per_frame > 0;
		}
		if (!waits) {
			first_portion_frame = Engine::get_singleton()->get_process_frames();
		}
	}

	const uint64_t id = ++last_sending_id;
	SceneNotificationSending new_sending;
	new_sending.id = id;
	new_sending.nodes = std::move(p_nodes);
	new_sending.notification = p_notification;
	new_sending.nodes_per_frame = p_nodes_per_frame;
	sendings.push_back(std::move(new_sending));
#ifdef DEBUG_ENABLED
	if (unlikely(recording)) {
		_add_record(sendings[sendings.size() - 1], p_target_text, waits);
	}
#endif // DEBUG_ENABLED

	if (!waits) {
		_tell_nodes(id);
	}
	return chosen_count;
}

// Returns the entry of a node that is still to be told, or null.
ObjectID *SceneNotificationServer::SceneNotificationSending::find_waiting(ObjectID p_node) {
	if (next_node >= nodes.size()) {
		return nullptr;
	}
	if (nodes[next_node] == p_node) { // Mostly right for a newer sending, as both lists have the order of the scene tree.
		return &nodes[next_node];
	}
	if (node_index.is_empty()) {
		node_index.reserve(nodes.size() - next_node);
		for (uint32_t i = next_node; i < nodes.size(); i++) {
			node_index.insert(nodes[i], i);
		}
	}
	const uint32_t *place = node_index.getptr(p_node);
	return place && *place >= next_node && nodes[*place] == p_node ? &nodes[*place] : nullptr;
}

// Skips nodes that are told or gone. After the last one it removes the sending, emits the signal and returns null.
SceneNotificationServer::SceneNotificationSending *SceneNotificationServer::_get_unfinished(uint64_t p_id) {
	for (uint32_t i = sendings.size(); i > 0; i--) {
		SceneNotificationSending &sending = sendings[i - 1];
		if (sending.id != p_id) {
			continue;
		}
		while (sending.next_node < sending.nodes.size() && !_get_waiting_node(sending.nodes[sending.next_node])) {
			sending.next_node++;
		}
		if (sending.next_node < sending.nodes.size()) {
			return &sending;
		}
		const int sent_notification = sending.notification;
		const int reached_count = sending.reached_count;
#ifdef DEBUG_ENABLED
		if (unlikely(recording)) {
			_record_end(sending);
		}
#endif // DEBUG_ENABLED
		sendings.remove_at(i - 1); // Before the signal: a listener may send again.
		emit_signal(SNAME("notification_sent"), sent_notification, reached_count);
		return nullptr;
	}
	return nullptr;
}

// Tells the node what the oldest sending before `p_id` still has for it. Returns false if there is none.
bool SceneNotificationServer::_tell_older(uint64_t p_id, ObjectID p_node) {
	for (SceneNotificationSending &older : sendings) {
		if (older.id >= p_id) {
			break;
		}
		ObjectID *entry = older.find_waiting(p_node);
		if (!entry) {
			continue;
		}
		*entry = ObjectID();
		older.reached_count++;
		const uint64_t older_id = older.id;
		Node *receiver = _get_waiting_node(p_node);
#ifdef DEBUG_ENABLED
		if (unlikely(recording)) {
			_record_node(older_id, receiver); // Before the notification: the node may free itself.
		}
#endif // DEBUG_ENABLED
		receiver->notification(older.notification);
		_get_unfinished(older_id);
		return true;
	}
	return false;
}

// Tells all nodes or, if the sending is spread, the ones of one frame.
void SceneNotificationServer::_tell_nodes(uint64_t p_id) {
	send_depth++; // Also counts for the listeners of the signal.
#ifdef DEBUG_ENABLED
	if (unlikely(recording)) {
		_record_turn(p_id);
	}
#endif // DEBUG_ENABLED
	int told_count = 0;
	while (SceneNotificationSending *sending = _get_unfinished(p_id)) {
		if (sending->nodes_per_frame > 0 && told_count == sending->nodes_per_frame) {
#ifdef DEBUG_ENABLED
			if (unlikely(recording)) {
				_record_portion(*sending);
			}
#endif // DEBUG_ENABLED
			break;
		}
		const ObjectID node = sending->nodes[sending->next_node];
		if (_tell_older(p_id, node)) {
			continue; // The node may be gone now, or told by a sending of its own.
		}
		sending->next_node++;
		sending->reached_count++;
		told_count++;
		Node *receiver = _get_waiting_node(node);
#ifdef DEBUG_ENABLED
		if (unlikely(recording)) {
			_record_node(p_id, receiver);
		}
#endif // DEBUG_ENABLED
		receiver->notification(sending->notification);
	}
	send_depth--;
	if (send_depth == 0) {
		chain_stopped = false;
	}
}

void SceneNotificationServer::_tell_next_portion() {
	const bool told_by_call = first_portion_frame == Engine::get_singleton()->get_process_frames();
	first_portion_frame = NO_FRAME;
	if (told_by_call) {
		return;
	}
	for (const SceneNotificationSending &sending : sendings) {
		if (sending.nodes_per_frame > 0) {
			_tell_nodes(sending.id);
			return;
		}
	}
}

void SceneNotificationServer::process() {
	_tell_next_portion();
#ifdef DEBUG_ENABLED
	if (unlikely(recording)) {
		_record_left_out();
		flush_records();
	}
#endif // DEBUG_ENABLED
}

// May run inside a notification, so it only empties entries. The sending itself ends at its next turn.
void SceneNotificationServer::node_removed(const Node *p_node) {
	for (SceneNotificationSending &sending : sendings) {
		ObjectID *entry = sending.find_waiting(p_node->get_instance_id());
		if (entry) {
			*entry = ObjectID();
		}
	}
}

void SceneNotificationServer::drop_sendings() {
	sendings.clear();
	first_portion_frame = NO_FRAME;
#ifdef DEBUG_ENABLED
	_set_recording(false);
#endif // DEBUG_ENABLED
}

#ifdef DEBUG_ENABLED
// Nine values in the order of the fields.
Array SceneNotificationServer::SceneNotificationRecord::get_values() const {
	return { time_usec, id, name, target_text, node_texts, node_classes, chosen_count, reached_count, frame_count };
}

// Sends "scene_notification_server:batch" with one array of values per record. One message per frame, because the
// debugger loses messages while too many are waiting. It is only split if it would get too large.
void SceneNotificationServer::flush_records() {
	Array batch;
	int batch_bytes = 0;
	const auto send_batch = [&]() {
		if (!batch.is_empty() && EngineDebugger::is_active()) {
			EngineDebugger::get_singleton()->send_message("scene_notification_server:batch", batch);
		}
		batch = Array(); // Not clear(): the debugger keeps the array until its thread has sent it.
		batch_bytes = 0;
	};
	for (const Variant &values : pending_values) {
		int bytes = 0;
		encode_variant(values, nullptr, bytes);
		if (batch_bytes + bytes > MAX_BATCH_BYTES) {
			send_batch();
		}
		batch.push_back(values);
		batch_bytes += bytes;
	}
	send_batch();
	pending_values.clear();
}

// The editor sends "scene_notification_server:record" with one bool.
Error SceneNotificationServer::_capture_message(void *p_user, const String &p_message, const Array &p_arguments, bool &r_captured) {
	r_captured = p_message == "record" && p_arguments.size() == 1 && p_arguments[0].get_type() == Variant::BOOL;
	if (r_captured) {
		static_cast<SceneNotificationServer *>(p_user)->_set_recording(p_arguments[0]);
	}
	return OK;
}

void SceneNotificationServer::_set_recording(bool p_recording) {
	if (recording == p_recording) {
		return;
	}
	flush_records(); // What ended in this frame belongs to the list too.
	recording = p_recording;
	records.clear();
	left_out_record = SceneNotificationRecord();
	recorded_count = 0;
}

// Returns null for a sending from before Record was switched on.
SceneNotificationServer::SceneNotificationRecord *SceneNotificationServer::_find_record(uint64_t p_id) {
	for (uint32_t i = records.size(); i > 0; i--) {
		if (records[i - 1].id == p_id) {
			return &records[i - 1];
		}
	}
	return left_out_record.id == p_id ? &left_out_record : nullptr;
}

void SceneNotificationServer::_add_record(const SceneNotificationSending &p_sending, const String &p_target_text, bool p_waits) {
	SceneNotificationRecord record;
	record.time_usec = OS::get_singleton()->get_ticks_usec();
	record.id = p_sending.id;
	record.name = get_notification_name(p_sending.notification);
	record.target_text = p_target_text;
	record.chosen_count = p_sending.nodes.size();
	if (recorded_count == MAX_RECORDED_SENDINGS) {
		left_out_record = record;
		return;
	}
	recorded_count++;
	if (p_waits) {
		pending_values.push_back(record.get_values());
	}
	records.push_back(std::move(record));
}

void SceneNotificationServer::_record_turn(uint64_t p_id) {
	SceneNotificationRecord *record = _find_record(p_id);
	if (record) {
		record->frame_count++;
	}
}

void SceneNotificationServer::_record_node(uint64_t p_id, const Node *p_node) {
	SceneNotificationRecord *record = _find_record(p_id);
	if (record && record != &left_out_record && record->node_texts.size() < MAX_RECORDED_NODES) {
		record->node_texts.push_back(String(p_node->get_path()));
		record->node_classes.push_back(p_node->get_class_name());
	}
}

void SceneNotificationServer::_record_portion(const SceneNotificationSending &p_sending) {
	SceneNotificationRecord *record = _find_record(p_sending.id);
	if (record && record != &left_out_record) {
		record->reached_count = p_sending.reached_count;
		pending_values.push_back(record->get_values());
	}
}

void SceneNotificationServer::_record_end(const SceneNotificationSending &p_sending) {
	SceneNotificationRecord *record = _find_record(p_sending.id);
	if (!record) {
		return;
	}
	record->reached_count = p_sending.reached_count;
	record->frame_count = MAX(record->frame_count, 1); // A newer sending may end it before its first turn.
	if (record != &left_out_record) { // That one is added by _record_left_out().
		pending_values.push_back(record->get_values());
		records.remove_at(record - records.ptr());
	}
}

// At the end of the frame.
void SceneNotificationServer::_record_left_out() {
	recorded_count = 0;
	if (left_out_record.id == 0) {
		return;
	}
	for (const SceneNotificationSending &sending : sendings) {
		if (sending.id == left_out_record.id) {
			return; // Its numbers are not final yet.
		}
	}
	pending_values.push_back(left_out_record.get_values());
	left_out_record = SceneNotificationRecord();
}
#endif // DEBUG_ENABLED

void SceneNotificationServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("register_notification", "name"), &SceneNotificationServer::register_notification);
	ClassDB::bind_method(D_METHOD("has_notification", "name"), &SceneNotificationServer::has_notification);
	ClassDB::bind_method(D_METHOD("get_notification_name", "notification"), &SceneNotificationServer::get_notification_name);
	ClassDB::bind_method(D_METHOD("send_to_all", "notification", "nodes_per_frame"), &SceneNotificationServer::send_to_all, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("send_to_subtree", "root", "notification", "nodes_per_frame"), &SceneNotificationServer::send_to_subtree, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("send_to_group", "group", "notification", "nodes_per_frame"), &SceneNotificationServer::send_to_group, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("send_to_type", "type", "notification", "nodes_per_frame"), &SceneNotificationServer::send_to_type, DEFVAL(0));

	ADD_SIGNAL(MethodInfo("notification_sent", PropertyInfo(Variant::INT, "notification"), PropertyInfo(Variant::INT, "node_count")));

	BIND_CONSTANT(FIRST_NOTIFICATION);
	BIND_CONSTANT(MAX_SEND_DEPTH);
}

SceneNotificationServer::SceneNotificationServer() {
	singleton = this;
#ifdef DEBUG_ENABLED
	EngineDebugger::register_message_capture("scene_notification_server", EngineDebugger::Capture(this, _capture_message));
#endif // DEBUG_ENABLED
}

SceneNotificationServer::~SceneNotificationServer() {
#ifdef DEBUG_ENABLED
	if (EngineDebugger::has_capture("scene_notification_server")) { // EngineDebugger::deinitialize() removes all captures.
		EngineDebugger::unregister_message_capture("scene_notification_server");
	}
#endif // DEBUG_ENABLED
	singleton = nullptr;
}
