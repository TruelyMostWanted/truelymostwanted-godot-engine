/**************************************************************************/
/*  test_scene_notifications_debugger_panel.cpp                           */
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

TEST_FORCE_LINK(test_scene_notifications_debugger_panel)

#ifdef TOOLS_ENABLED

#include "core/string/translation_server.h"
#include "editor/debugger/scene_notifications_debugger_plugin.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"
#include "tests/test_tools.h"

namespace TestSceneNotificationsDebuggerPanel {

// The columns of the list, as in the mockup.
constexpr int COLUMN_NOTIFICATION = 1;
constexpr int COLUMN_SENT_TO = 2;
constexpr int COLUMN_NODES = 3;

// As the game sends it: [time_usec, id, name, target_text, node_texts, node_classes, chosen_count, reached_count, frame_count].
static Array _make_record(uint64_t p_id, const StringName &p_name, const String &p_target, int p_chosen = 1, int p_reached = 1) {
	return Array({ 1000, p_id, p_name, p_target, PackedStringArray({ "/root/Village" }), PackedStringArray({ "Node" }), p_chosen, p_reached, 1 });
}

// Records whose target is their ID.
static Array _make_records(int p_first_id, int p_count) {
	Array records;
	for (int id = p_first_id; id < p_first_id + p_count; id++) {
		records.push_back(_make_record(id, "village/rain", itos(id)));
	}
	return records;
}

struct PanelFixture {
	Ref<EditorDebuggerSession> session;
	SceneNotificationsDebuggerPanel *panel = nullptr;

	// The list is only updated while it is visible, and at once when it gets visible.
	void add_batch(const Array &p_records) {
		panel->hide();
		panel->add_batch(p_records);
		panel->show();
	}

	void set_filter(const String &p_filter) {
		panel->get_filter_edit()->set_text(p_filter);
		panel->get_filter_edit()->emit_signal(SceneStringName(text_changed), p_filter);
	}

	void press_record(bool p_pressed) {
		ERR_PRINT_OFF; // The session has no debugger.
		panel->get_record_button()->set_pressed(p_pressed);
		ERR_PRINT_ON;
	}

	PackedStringArray get_texts(int p_column) const {
		PackedStringArray texts;
		const TreeItem *root = panel->get_list()->get_root();
		for (TreeItem *row = root ? root->get_first_child() : nullptr; row; row = row->get_next()) {
			texts.push_back(row->get_text(p_column));
		}
		return texts;
	}

	String get_count_text() const { return panel->get_count_label()->get_text(); }
	String get_hint() const { return panel->get_hint_label()->get_text(); }

	PanelFixture() {
		TranslationServer::get_singleton()->set_locale("en"); // The editor settings take the language of the computer.
		ERR_PRINT_OFF; // A session without a debugger is enough for its signals.
		session = memnew(EditorDebuggerSession(nullptr));
		ERR_PRINT_ON;
		panel = memnew(SceneNotificationsDebuggerPanel(session));
		SceneTree::get_singleton()->get_root()->add_child(panel);
	}
	~PanelFixture() { memdelete(panel); }
};

TEST_CASE("[SceneTree][Editor][SceneNotificationsDebuggerPanel] REQ-21: The list keeps the last 1,000 notifications and counts the others") {
	PanelFixture fixture;
	ErrorDetector detector;

	// The game left out 601 and 602, the list drops the first 5.
	fixture.add_batch(_make_records(1, 600));
	CHECK(fixture.get_texts(COLUMN_SENT_TO).size() == 600);
	CHECK(fixture.get_count_text() == "600 notifications");
	fixture.add_batch(_make_records(603, 405));
	PackedStringArray targets = fixture.get_texts(COLUMN_SENT_TO);
	REQUIRE(targets.size() == 1000);
	CHECK(targets[0] == "6");
	CHECK(targets[999] == "1007");
	CHECK(fixture.get_count_text() == "last 1,000 notifications, 7 left out");

	// More than the list holds at once: every row is replaced, in the right order.
	fixture.add_batch(_make_records(1008, 1200));
	targets = fixture.get_texts(COLUMN_SENT_TO);
	REQUIRE(targets.size() == 1000);
	bool in_order = true;
	for (int i = 0; i < 1000; i++) {
		in_order = in_order && targets[i] == itos(1208 + i);
	}
	CHECK(in_order);
	CHECK(fixture.get_count_text() == "last 1,000 notifications, 1,207 left out");

	// The next game starts with an empty list and counts from 1 again.
	fixture.session->emit_signal("started");
	CHECK(fixture.get_texts(COLUMN_SENT_TO).is_empty());
	CHECK(fixture.get_count_text().is_empty());
	fixture.add_batch(_make_records(1, 1));
	CHECK(fixture.get_texts(COLUMN_SENT_TO) == PackedStringArray({ "1" }));
	CHECK(fixture.get_count_text() == "1 notification");
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[SceneTree][Editor][SceneNotificationsDebuggerPanel] REQ-20: A newer record of a spread sending replaces the older one") {
	PanelFixture fixture;
	Array records;
	records.push_back(_make_record(1, "village/night", "all", 312, 100));
	records.push_back(_make_record(2, "village/rain", "all", 5, 5));
	records.push_back(_make_record(1, "village/night", "all", 312, 200));
	fixture.add_batch(records);
	CHECK(fixture.get_texts(COLUMN_NODES) == PackedStringArray({ "200 of 312", "5" }));
	records.clear();
	records.push_back(_make_record(1, "village/night", "all", 312, 312));
	fixture.add_batch(records);
	CHECK(fixture.get_texts(COLUMN_NODES) == PackedStringArray({ "312", "5" }));
	CHECK(fixture.get_count_text() == "2 notifications");
}

TEST_CASE("[SceneTree][Editor][SceneNotificationsDebuggerPanel] REQ-20: The filter finds a part of the name or of the target") {
	PanelFixture fixture;
	ErrorDetector detector;
	Array records;
	records.push_back(_make_record(1, "village/day", "all"));
	records.push_back(_make_record(2, "village/rain", "subtree /root/Village/Market"));
	records.push_back(_make_record(3, "market/closing", "group inns"));
	fixture.add_batch(records);
	CHECK(fixture.get_texts(COLUMN_NOTIFICATION) == PackedStringArray({ "village/day", "village/rain", "market/closing" }));
	CHECK(fixture.get_count_text() == "3 notifications");

	fixture.set_filter("MARKET");
	CHECK(fixture.get_texts(COLUMN_NOTIFICATION) == PackedStringArray({ "village/rain", "market/closing" }));
	CHECK(fixture.get_count_text() == "2 of 3 notifications");
	CHECK(fixture.get_hint().is_empty());
	fixture.set_filter("snow");
	CHECK(fixture.get_texts(COLUMN_NOTIFICATION).is_empty());
	CHECK(fixture.get_count_text() == "0 of 3 notifications");
	CHECK(fixture.get_hint() == String(U"No name or target contains \u201Csnow\u201D."));

	// It also counts for new notifications.
	fixture.set_filter("inns");
	records.clear();
	records.push_back(_make_record(8, "village/night", "group inns"));
	records.push_back(_make_record(9, "village/night", "all"));
	fixture.add_batch(records);
	CHECK(fixture.get_texts(COLUMN_NOTIFICATION) == PackedStringArray({ "market/closing", "village/night" }));
	CHECK(fixture.get_count_text() == "2 of 5 notifications, 4 left out");

	fixture.set_filter("");
	CHECK(fixture.get_texts(COLUMN_NOTIFICATION).size() == 5);
	CHECK(fixture.get_count_text() == "last 5 notifications, 4 left out");
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[SceneTree][Editor][SceneNotificationsDebuggerPanel] Record pressed again does not count what was sent in between") {
	PanelFixture fixture;
	fixture.press_record(true);
	Array records = _make_records(1, 2);
	records.push_back(_make_record(4, "village/rain", "4"));
	fixture.add_batch(records);
	CHECK(fixture.get_count_text() == "last 3 notifications, 1 left out");

	fixture.press_record(false);
	fixture.press_record(true);
	fixture.add_batch(_make_records(3, 1)); // Too late.
	CHECK(fixture.get_count_text() == "last 3 notifications, 1 left out");
	fixture.add_batch(_make_records(10, 2));
	CHECK(fixture.get_texts(COLUMN_SENT_TO) == PackedStringArray({ "1", "2", "4", "10", "11" }));
	CHECK(fixture.get_count_text() == "last 5 notifications, 1 left out");
}

TEST_CASE("[SceneTree][Editor][SceneNotificationsDebuggerPanel] Without a filter there is no sentence about a missing hit") {
	PanelFixture fixture;
	CHECK(fixture.get_hint() == "Press Record to see the scene notifications of the running game.");
	fixture.press_record(true);
	CHECK(fixture.get_hint().is_empty());
	fixture.panel->add_batch(_make_records(1, 1)); // The panel is visible: its row comes with the timer.
	REQUIRE(fixture.get_texts(COLUMN_SENT_TO).is_empty());
	fixture.press_record(false);
	CHECK(fixture.get_hint().is_empty());
}

TEST_CASE("[SceneTree][Editor][SceneNotificationsDebuggerPanel] A batch with a wrong record gives one error and changes nothing") {
	PanelFixture fixture;
	fixture.add_batch(_make_records(1, 1));

	Variant wrong_record;
	Array record = _make_record(3, "village/night", "all");
	SUBCASE("Not an array") {
		wrong_record = "village/night";
	}
	SUBCASE("A value is missing") {
		record.resize(8);
		wrong_record = record;
	}
	SUBCASE("A value has the wrong type") {
		record[7] = "1";
		wrong_record = record;
	}
	SUBCASE("No ID") {
		record[1] = 0;
		wrong_record = record;
	}
	SUBCASE("A node without a class") {
		record[5] = PackedStringArray();
		wrong_record = record;
	}
	Array records = _make_records(2, 1);
	records.push_back(wrong_record);
	ErrorDetector detector;
	ERR_PRINT_OFF;
	fixture.add_batch(records);
	ERR_PRINT_ON;
	CHECK(detector.has_error);
	CHECK(fixture.get_texts(COLUMN_SENT_TO) == PackedStringArray({ "1" }));
	CHECK(fixture.get_count_text() == "1 notification");

	// The next one arrives.
	detector.clear();
	fixture.add_batch(_make_records(2, 1));
	CHECK(fixture.get_texts(COLUMN_SENT_TO) == PackedStringArray({ "1", "2" }));
	CHECK(fixture.get_count_text() == "2 notifications");
	CHECK_FALSE(detector.has_error);
}

} // namespace TestSceneNotificationsDebuggerPanel

#endif // TOOLS_ENABLED
