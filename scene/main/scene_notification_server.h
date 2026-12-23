/**************************************************************************/
/*  scene_notification_server.h                                           */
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

#include "core/object/object.h"
#include "core/os/rw_lock.h"
#include "core/string/string_name.h"
#include "core/templates/a_hash_map.h"
#include "core/templates/local_vector.h"

class Node;

// Gives each notification name its own number and sends it to nodes of the scene tree (#1116).
// A number is valid until the game ends. Every method can be called from any thread, nodes are told on the main thread.
class SceneNotificationServer : public Object {
	GDCLASS(SceneNotificationServer, Object);

	static SceneNotificationServer *singleton;

	// The place of a name in `names` plus FIRST_NOTIFICATION is its number.
	struct SceneNotificationNames {
		LocalVector<StringName> names;
		AHashMap<StringName, int32_t> numbers;
	};

	// One running send_to_ call.
	struct SceneNotificationSending {
		uint64_t id = 0;
		LocalVector<ObjectID> nodes; // In the order of telling. 0 = told early because of a newer sending, or left the tree.
		AHashMap<ObjectID, uint32_t> node_index; // Node to place in `nodes`, filled when a newer sending or a leaving node needs it.
		int32_t notification = 0;
		int32_t nodes_per_frame = 0; // 0 tells all at once.
		uint32_t next_node = 0;
		int32_t reached_count = 0;

		ObjectID *find_waiting(ObjectID p_node);
	};

	// The class or script that send_to_type() looks for, with the rules of Node::find_children().
	struct SceneNotificationType {
		StringName name;
		String script_path;

		bool is_known() const;
		bool matches(const Node *p_node) const;

		SceneNotificationType(const String &p_type);
	};

#ifdef DEBUG_ENABLED
	// What the debugger shows of one sending. It holds texts, as the nodes may be freed when I read them.
	struct SceneNotificationRecord {
		uint64_t time_usec = 0;
		uint64_t id = 0;
		StringName name;
		String target_text;
		PackedStringArray node_texts; // Only nodes that were told, and only the first MAX_RECORDED_NODES.
		PackedStringArray node_classes;
		int32_t chosen_count = 0;
		int32_t reached_count = 0;
		int32_t frame_count = 0; // 0 while the sending waits for an older one.

		Array get_values() const;
	};
#endif // DEBUG_ENABLED

	static constexpr uint64_t NO_FRAME = UINT64_MAX;

	SceneNotificationNames notification_names;
	mutable RWLock names_lock;

	// Oldest first. A told node may send again, so pointers into it are invalid after every notification and signal.
	LocalVector<SceneNotificationSending> sendings;
	uint64_t last_sending_id = 0;
	int send_depth = 0;
	bool chain_stopped = false; // MAX_SEND_DEPTH was reached: nothing is sent until the outermost sending has returned.
	uint64_t first_portion_frame = NO_FRAME; // The frame in which a call told the first nodes of a spread sending.

#ifdef DEBUG_ENABLED
	static constexpr int MAX_RECORDED_NODES = 200; // Per sending.
	static constexpr int MAX_RECORDED_SENDINGS = 200; // Per frame.
	static constexpr int MAX_BATCH_BYTES = 4 * 1024 * 1024; // The debugger loses a message of more than 8 MiB.

	// Only used on the main thread. A told node may switch Record off, so look a record up again after every notification and signal.
	bool recording = false;
	LocalVector<SceneNotificationRecord> records; // One per running recorded sending.
	SceneNotificationRecord left_out_record; // The newest sending above the limit, without nodes, so that the editor sees the gap in the IDs. ID 0 = none.
	int recorded_count = 0; // New records in this frame.
	Array pending_values; // The values of the records that go to the editor at the end of the frame.

	static Error _capture_message(void *p_user, const String &p_message, const Array &p_arguments, bool &r_captured);
	void _set_recording(bool p_recording);
	SceneNotificationRecord *_find_record(uint64_t p_id);
	void _add_record(const SceneNotificationSending &p_sending, const String &p_target_text, bool p_waits);
	void _record_turn(uint64_t p_id);
	void _record_node(uint64_t p_id, const Node *p_node);
	void _record_portion(const SceneNotificationSending &p_sending);
	void _record_end(const SceneNotificationSending &p_sending);
	void _record_left_out();
#endif // DEBUG_ENABLED

	bool _is_recording() const {
#ifdef DEBUG_ENABLED
		return recording;
#else
		return false;
#endif // DEBUG_ENABLED
	}

	static Node *_get_waiting_node(ObjectID p_node);
	static void _add_if_reacts(const Node *p_node, LocalVector<ObjectID> &r_nodes);
	static void _add_receivers(Node *p_node, LocalVector<ObjectID> &r_nodes, const SceneNotificationType *p_type = nullptr);

	bool _can_send(const char *p_function, int p_notification, int p_nodes_per_frame);
	int _send(LocalVector<ObjectID> &&p_nodes, int p_notification, int p_nodes_per_frame, const String &p_target_text);
	SceneNotificationSending *_get_unfinished(uint64_t p_id);
	bool _tell_older(uint64_t p_id, ObjectID p_node);
	void _tell_nodes(uint64_t p_id);
	void _tell_next_portion();
	void _send_to_subtree_from_thread(uint64_t p_root_id, int p_notification, int p_nodes_per_frame);

protected:
	static void _bind_methods();

public:
	static constexpr int FIRST_NOTIFICATION = 1000000000; // Godot's own numbers end at 10000.
	static constexpr int MAX_SEND_DEPTH = 64;

	static SceneNotificationServer *get_singleton();

	int register_notification(const StringName &p_name);
	bool has_notification(const StringName &p_name) const;
	StringName get_notification_name(int p_notification) const;

	int send_to_all(int p_notification, int p_nodes_per_frame = 0);
	int send_to_subtree(RequiredParam<Node> p_root, int p_notification, int p_nodes_per_frame = 0);
	int send_to_group(const StringName &p_group, int p_notification, int p_nodes_per_frame = 0);
	int send_to_type(const String &p_type, int p_notification, int p_nodes_per_frame = 0);

	// Called by SceneTree: once per frame, and when the tree ends.
	void process();
	void drop_sendings();
#ifdef DEBUG_ENABLED
	void flush_records(); // Called by process(), public for tests.
#endif // DEBUG_ENABLED
	// Called by a node after it left the tree.
	void node_removed(const Node *p_node);

	SceneNotificationServer();
	~SceneNotificationServer();
};
