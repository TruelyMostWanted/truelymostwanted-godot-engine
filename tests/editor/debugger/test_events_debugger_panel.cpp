/**************************************************************************/
/*  test_events_debugger_panel.cpp                                        */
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

TEST_FORCE_LINK(test_events_debugger_panel)

#ifdef TOOLS_ENABLED

#include "core/string/translation_server.h"
#include "editor/debugger/events_debugger_plugin.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"
#include "tests/test_tools.h"

namespace TestEventsDebuggerPanel {

// The columns of the list, as in the mockup.
constexpr int COLUMN_EVENT = 1;
constexpr int COLUMN_PAYLOAD = 3;

// As the game sends it: [time_usec, sender_id, event, sender_text, payload_text, listener_count].
static Array _make_row(const StringName &p_event, const String &p_sender, const String &p_payload) {
	return Array({ 1000, p_sender.is_empty() ? 0 : 1, p_event, p_sender, p_payload, 1 });
}

// Events whose payloads count up.
static Array _make_rows(int p_first, int p_count) {
	Array rows;
	for (int i = 0; i < p_count; i++) {
		rows.push_back(_make_row("enemy/defeated", "Goblin", itos(p_first + i)));
	}
	return rows;
}

struct PanelFixture {
	Ref<EditorDebuggerSession> session;
	EventsDebuggerPanel *panel = nullptr;

	// The list is only updated while it is visible, and at once when it gets visible.
	void add_batch(const Array &p_rows, uint64_t p_left_out) {
		panel->hide();
		panel->add_batch(p_rows, p_left_out);
		panel->show();
	}

	void set_filter(const String &p_filter) {
		panel->get_filter_edit()->set_text(p_filter);
		panel->get_filter_edit()->emit_signal(SceneStringName(text_changed), p_filter);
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

	PanelFixture() {
		TranslationServer::get_singleton()->set_locale("en"); // The editor settings take the language of the computer.
		ERR_PRINT_OFF; // A session without a debugger is enough for its signals.
		session = memnew(EditorDebuggerSession(nullptr));
		ERR_PRINT_ON;
		panel = memnew(EventsDebuggerPanel(session));
		SceneTree::get_singleton()->get_root()->add_child(panel);
	}
	~PanelFixture() { memdelete(panel); }
};

TEST_CASE("[SceneTree][Editor][EventsDebuggerPanel] REQ-20: The list keeps the last 1,000 events and counts the others") {
	PanelFixture fixture;
	ErrorDetector detector;

	// The game left out 2, the buffer drops the first 5.
	fixture.add_batch(_make_rows(0, 600), 2);
	CHECK(fixture.get_texts(COLUMN_PAYLOAD).size() == 600);
	CHECK(fixture.get_count_text() == "last 600 events, 2 left out");
	fixture.add_batch(_make_rows(600, 405), 0);
	PackedStringArray payloads = fixture.get_texts(COLUMN_PAYLOAD);
	REQUIRE(payloads.size() == 1000);
	CHECK(payloads[0] == "5");
	CHECK(payloads[999] == "1004");
	CHECK(fixture.get_count_text() == "last 1,000 events, 7 left out");

	// More than the buffer holds at once: every row is replaced, in the right order.
	fixture.add_batch(_make_rows(1005, 1200), 0);
	payloads = fixture.get_texts(COLUMN_PAYLOAD);
	REQUIRE(payloads.size() == 1000);
	bool in_order = true;
	for (int i = 0; i < 1000; i++) {
		in_order = in_order && payloads[i] == itos(1205 + i);
	}
	CHECK(in_order);
	CHECK(fixture.get_count_text() == "last 1,000 events, 1,207 left out");

	// The next game starts with an empty list.
	fixture.session->emit_signal("started");
	CHECK(fixture.get_texts(COLUMN_PAYLOAD).is_empty());
	CHECK(fixture.get_count_text().is_empty());
	fixture.add_batch(_make_rows(0, 1), 0);
	CHECK(fixture.get_texts(COLUMN_PAYLOAD) == PackedStringArray({ "0" }));
	CHECK(fixture.get_count_text() == "1 event");
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[SceneTree][Editor][EventsDebuggerPanel] REQ-19: The filter finds a part of the event name or of the sender") {
	PanelFixture fixture;
	ErrorDetector detector;
	Array rows;
	rows.push_back(_make_row("enemy/defeated", "Goblin (/root/Arena/Goblin)", "10"));
	rows.push_back(_make_row("wave/started", "", "goblin"));
	rows.push_back(_make_row("boss/angry", "Troll (/root/Arena/Troll)", "wave"));
	fixture.add_batch(rows, 0);
	CHECK(fixture.get_texts(COLUMN_EVENT) == PackedStringArray({ "enemy/defeated", "wave/started", "boss/angry" }));
	CHECK(fixture.get_count_text() == "3 events");

	// The payload does not count.
	fixture.set_filter("GOBLIN");
	CHECK(fixture.get_texts(COLUMN_EVENT) == PackedStringArray({ "enemy/defeated" }));
	CHECK(fixture.get_count_text() == "1 of 3 events");
	fixture.set_filter("wave");
	CHECK(fixture.get_texts(COLUMN_EVENT) == PackedStringArray({ "wave/started" }));
	fixture.set_filter("arena");
	CHECK(fixture.get_texts(COLUMN_EVENT) == PackedStringArray({ "enemy/defeated", "boss/angry" }));
	fixture.set_filter("quest");
	CHECK(fixture.get_texts(COLUMN_EVENT).is_empty());
	CHECK(fixture.get_count_text() == "0 of 3 events");

	// It also counts for new events.
	fixture.set_filter("boss");
	rows.clear();
	rows.push_back(_make_row("boss/defeated", "", ""));
	rows.push_back(_make_row("wave/started", "", ""));
	fixture.add_batch(rows, 4);
	CHECK(fixture.get_texts(COLUMN_EVENT) == PackedStringArray({ "boss/angry", "boss/defeated" }));
	CHECK(fixture.get_count_text() == "2 of 5 events, 4 left out");

	fixture.set_filter("");
	CHECK(fixture.get_texts(COLUMN_EVENT) == PackedStringArray({ "enemy/defeated", "wave/started", "boss/angry", "boss/defeated", "wave/started" }));
	CHECK(fixture.get_count_text() == "last 5 events, 4 left out");
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[SceneTree][Editor][EventsDebuggerPanel] A batch with a wrong row gives an error and changes nothing") {
	PanelFixture fixture;
	fixture.add_batch(_make_rows(0, 1), 0);

	Variant wrong_row;
	SUBCASE("Not an array") {
		wrong_row = "enemy/defeated";
	}
	SUBCASE("A field is missing") {
		Array row = _make_row("enemy/defeated", "Goblin", "1");
		row.resize(5);
		wrong_row = row;
	}
	SUBCASE("A field has the wrong type") {
		Array row = _make_row("enemy/defeated", "Goblin", "1");
		row[5] = "1";
		wrong_row = row;
	}
	Array rows = _make_rows(1, 1);
	rows.push_back(wrong_row);
	ErrorDetector detector;
	ERR_PRINT_OFF;
	fixture.add_batch(rows, 3);
	ERR_PRINT_ON;
	CHECK(detector.has_error);
	CHECK(fixture.get_texts(COLUMN_PAYLOAD) == PackedStringArray({ "0" }));
	CHECK(fixture.get_count_text() == "1 event");

	// The next one arrives.
	detector.clear();
	fixture.add_batch(_make_rows(1, 1), 0);
	CHECK(fixture.get_texts(COLUMN_PAYLOAD) == PackedStringArray({ "0", "1" }));
	CHECK(fixture.get_count_text() == "2 events");
	CHECK_FALSE(detector.has_error);
}

} // namespace TestEventsDebuggerPanel

#endif // TOOLS_ENABLED
