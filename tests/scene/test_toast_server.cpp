/**************************************************************************/
/*  test_toast_server.cpp                                                 */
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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_toast_server)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/os/thread.h"
#include "scene/main/toast_server.h"
#include "scene/resources/image_texture.h"
#include "tests/test_tools.h"

namespace TestToastServer {

static const int64_t FRAME = 100'000; // The longest time that one frame counts, 0.1 seconds.

static PackedStringArray signals; // Every signal as one text, such as "closed Rain 0".

static void on_shown(const Ref<ToastMessage> &p_toast) {
	CHECK(Thread::is_main_thread());
	signals.push_back("shown " + p_toast->get_text());
}

static void on_repeated(const Ref<ToastMessage> &p_toast, int p_count) {
	CHECK(Thread::is_main_thread());
	signals.push_back(vformat("repeated %s %d", p_toast->get_text(), p_count));
}

static void on_closed(const Ref<ToastMessage> &p_toast, int p_reason) {
	CHECK(Thread::is_main_thread());
	signals.push_back(vformat("closed %s %d", p_toast->get_text(), p_reason));
}

static PackedStringArray take_signals() {
	PackedStringArray result = signals;
	signals.clear();
	return result;
}

static PackedStringArray texts(const TypedArray<ToastMessage> &p_toasts) {
	PackedStringArray result;
	for (int i = 0; i < p_toasts.size(); i++) {
		const Ref<ToastMessage> toast = p_toasts[i];
		result.push_back(toast->get_text());
	}
	return result;
}

static PackedStringArray shown() {
	return texts(ToastServer::get_singleton()->get_shown_toasts());
}

static PackedStringArray waiting() {
	return texts(ToastServer::get_singleton()->get_waiting_toasts());
}

// A view without a look: so many places, and what it was told to show.
class TestView : public ToastServer::View {
public:
	uint32_t places = 3;
	PackedStringArray drawn;

	virtual bool can_show_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) const override { return p_toasts.size() <= places; }
	virtual void update_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) override {
		drawn.clear();
		for (const Ref<ToastMessage> &toast : p_toasts) {
			drawn.push_back(toast->get_text());
		}
	}

	TestView(uint32_t p_places = 3) {
		places = p_places;
		ToastServer::get_singleton()->add_view(this);
	}
	virtual ~TestView() override { ToastServer::get_singleton()->remove_view(this); }
};

// An empty queue with the start values, before and after each test.
struct Queue {
	ToastServer *server = ToastServer::get_singleton();

	void reset() {
		server->set_default_duration(TimeSpan::from_seconds(4));
		server->set_max_waiting_count(20);
		server->set_paused(false);
		server->finish();
		signals.clear();
	}

	Ref<ToastMessage> push(const String &p_text, ToastMessage::Priority p_priority = ToastMessage::PRIORITY_NORMAL, double p_seconds = 0.0) {
		Ref<ToastMessage> toast;
		toast.instantiate();
		toast->set_text(p_text);
		toast->set_priority(p_priority);
		toast->set_duration(TimeSpan::from_seconds(p_seconds));
		return server->push_toast(toast);
	}

	void frames(int p_count) {
		for (int i = 0; i < p_count; i++) {
			server->process(FRAME);
		}
	}

	Queue() {
		reset();
		server->connect("toast_shown", callable_mp_static(&on_shown));
		server->connect("toast_repeated", callable_mp_static(&on_repeated));
		server->connect("toast_closed", callable_mp_static(&on_closed));
	}
	~Queue() {
		server->disconnect("toast_shown", callable_mp_static(&on_shown));
		server->disconnect("toast_repeated", callable_mp_static(&on_repeated));
		server->disconnect("toast_closed", callable_mp_static(&on_closed));
		reset();
	}
};

TEST_CASE("[ToastServer] The start values are the project settings") {
	CHECK(ProjectSettings::get_singleton()->get_setting("gui/toasts/default_duration") == Variant(TimeSpan::from_seconds(4)));
	CHECK(ProjectSettings::get_singleton()->get_setting("gui/toasts/max_waiting_count") == Variant(20));
	CHECK(Engine::get_singleton()->get_singleton_object("ToastServer") == ToastServer::get_singleton());
	CHECK(int(ToastServer::CLOSE_REASON_EXPIRED) == 0);
	CHECK(int(ToastServer::CLOSE_REASON_MAX) == 4);
}

TEST_CASE("[ToastServer] REQ-1: one line shows a text for 4 seconds") {
	Queue queue;
	TestView view;
	Ref<ToastMessage> toast = queue.server->push_text("Game saved", ToastMessage::KIND_SUCCESS);
	REQUIRE(toast.is_valid());
	CHECK(toast->get_text() == "Game saved");
	CHECK(toast->get_kind() == ToastMessage::KIND_SUCCESS);
	CHECK(queue.server->push_text("Rain")->get_kind() == ToastMessage::KIND_INFO);
	CHECK(shown().is_empty()); // At the end of the frame.

	queue.frames(1);
	CHECK(shown() == PackedStringArray({ "Game saved", "Rain" }));
	CHECK(view.drawn == PackedStringArray({ "Game saved", "Rain" }));
	queue.frames(39);
	CHECK(shown().size() == 2);
	queue.frames(1);
	CHECK(shown().is_empty());
	CHECK(view.drawn.is_empty());
}

TEST_CASE("[ToastServer] REQ-4: at most as many toasts as there are places show, the others wait in order") {
	Queue queue;
	TestView view(3);
	for (const char *text : { "A", "B", "C", "D", "E" }) {
		queue.push(text);
	}
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "A", "B", "C" }));
	CHECK(waiting() == PackedStringArray({ "D", "E" }));

	view.places = 1; // The oldest ones go back, and keep their age.
	queue.server->update_view(&view);
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "C" }));
	CHECK(waiting() == PackedStringArray({ "A", "B", "D", "E" }));

	view.places = 0; // One always shows.
	queue.server->update_view(&view);
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "C" }));
}

TEST_CASE("[ToastServer] REQ-5: a more important toast makes room, the other one comes back for the rest of its time") {
	Queue queue;
	TestView view(2);
	queue.push("Rain", ToastMessage::PRIORITY_NORMAL, 1.0);
	queue.push("Mia", ToastMessage::PRIORITY_NORMAL, 9.0);
	queue.push("Saved", ToastMessage::PRIORITY_NORMAL, 9.0);
	queue.frames(6); // Rain has 0.5 seconds left.
	take_signals();

	Ref<ToastMessage> lost = queue.push("Lost", ToastMessage::PRIORITY_HIGH, 9.0);
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "Mia", "Lost" }));
	CHECK(waiting() == PackedStringArray({ "Rain", "Saved" }));
	CHECK(take_signals() == PackedStringArray({ "shown Lost" }));

	queue.server->close_toast(lost);
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "Mia", "Rain" }));
	take_signals();
	queue.frames(3); // Of the 0.5 seconds, one frame was gone before it made room.
	CHECK(take_signals().is_empty());
	queue.frames(1);
	CHECK(take_signals() == PackedStringArray({ "closed Rain 0", "shown Saved" }));
}

TEST_CASE("[ToastServer] REQ-5: a less important toast waits, the most important one is next") {
	Queue queue;
	TestView view(1);
	queue.push("Lost", ToastMessage::PRIORITY_HIGH);
	queue.frames(1);
	queue.push("Low", ToastMessage::PRIORITY_LOW);
	queue.push("Normal");
	Ref<ToastMessage> high = queue.push("High", ToastMessage::PRIORITY_HIGH);
	queue.frames(1);
	CHECK(shown() == PackedStringArray({ "Lost" }));
	CHECK(waiting() == PackedStringArray({ "High", "Normal", "Low" }));
	high->set_priority(ToastMessage::PRIORITY_LOW);
	CHECK(waiting() == PackedStringArray({ "Normal", "Low", "High" }));
}

TEST_CASE("[ToastServer] REQ-6: an equal toast counts up and starts the time again") {
	Queue queue;
	TestView view(1);
	Ref<ToastMessage> first = queue.push("Carrot", ToastMessage::PRIORITY_NORMAL, 1.0);
	queue.frames(6);
	CHECK(queue.server->get_repeat_count(first) == 1);
	take_signals();

	CHECK(queue.push("Carrot") == first);
	CHECK(queue.server->push_toast(first) == first);
	CHECK(queue.server->get_repeat_count(first) == 3);
	queue.frames(1);
	CHECK(take_signals() == PackedStringArray({ "repeated Carrot 3" })); // One signal for both.
	queue.frames(8);
	CHECK(shown().size() == 1);
	queue.frames(1);
	CHECK(take_signals() == PackedStringArray({ "closed Carrot 0" }));
	CHECK(queue.server->get_repeat_count(first) == 0);

	// Also while it waits, and only if it looks the same.
	queue.push("Stays", ToastMessage::PRIORITY_HIGH);
	Ref<ToastMessage> waits = queue.push("Waits");
	queue.frames(1);
	CHECK(queue.push("Waits") == waits);
	CHECK(queue.server->push_text("Waits", ToastMessage::KIND_ERROR) != waits);
	CHECK(waiting() == PackedStringArray({ "Waits", "Waits" }));
	CHECK(queue.server->get_repeat_count(waits) == 2);
	CHECK(queue.server->get_repeat_count(Ref<ToastMessage>()) == 0);

	// A toast that changed is compared as it looks now.
	waits->set_text("Changed");
	CHECK(queue.push("Changed") == waits);
	CHECK(queue.push("Waits") != waits);
}

TEST_CASE("[ToastServer] REQ-7: the oldest of the least important ones is dropped") {
	Queue queue;
	TestView view(1);
	queue.server->set_max_waiting_count(2);
	queue.push("Shows", ToastMessage::PRIORITY_HIGH);
	queue.push("Low 1", ToastMessage::PRIORITY_LOW);
	queue.push("Normal 1");
	queue.push("Low 2", ToastMessage::PRIORITY_LOW);
	queue.push("Normal 2");
	queue.push("Normal 3");
	queue.frames(1);
	CHECK(waiting() == PackedStringArray({ "Normal 2", "Normal 3" }));
	CHECK(take_signals() == PackedStringArray({ "shown Shows", "closed Low 1 3", "closed Low 2 3", "closed Normal 1 3" }));

	queue.server->set_max_waiting_count(1); // At once.
	CHECK(waiting() == PackedStringArray({ "Normal 3" }));

	// With 0, only a toast that finds a place stays.
	queue.server->close_all_toasts();
	queue.server->set_max_waiting_count(0);
	queue.push("Finds a place");
	queue.push("Too late");
	queue.frames(1);
	CHECK(shown() == PackedStringArray({ "Finds a place" }));
	CHECK(waiting().is_empty());
}

TEST_CASE("[ToastServer] REQ-7: many toasts in one frame leave only what may wait") {
	Queue queue;
	TestView view(3);
	for (int i = 0; i < 1000; i++) {
		queue.push(itos(i));
	}
	queue.frames(1);
	CHECK(shown() == PackedStringArray({ "0", "1", "2" }));
	CHECK(waiting().size() == 20);
	CHECK(waiting()[0] == "980");
	CHECK(take_signals().size() == 3 + 977);
}

TEST_CASE("[ToastServer] REQ-8: the time runs only while a view shows the toast, a long frame counts little") {
	Queue queue;
	Ref<ToastMessage> toast;
	{
		TestView view;
		toast = queue.push("Rain", ToastMessage::PRIORITY_NORMAL, 0.5);
		queue.frames(1);
		queue.server->process(60'000'000); // A loading hitch of a minute: 0.1 seconds.
		CHECK(shown().size() == 1);

		queue.server->set_view_hovered(&view, true); // The mouse rests on it.
		queue.frames(20);
		CHECK(shown().size() == 1);
		queue.server->set_view_hovered(&view, false);
	}
	queue.frames(20); // No view.
	CHECK(shown().size() == 1);

	TestView view;
	queue.frames(3);
	CHECK(shown().size() == 1);
	queue.frames(1);
	CHECK(shown().is_empty());
}

TEST_CASE("[ToastServer] REQ-9: a persistent toast stays until the script closes it") {
	Queue queue;
	TestView view;
	Ref<ToastMessage> toast = queue.push("Lost", ToastMessage::PRIORITY_NORMAL, 0.2);
	toast->set_persistent(true);
	queue.frames(100);
	CHECK(shown().size() == 1);
	toast->set_persistent(false); // Its time starts again.
	queue.frames(1);
	CHECK(shown().size() == 1);
	queue.frames(1);
	CHECK(shown().is_empty());
}

TEST_CASE("[ToastServer] REQ-10: the queue follows a toast that changes") {
	Queue queue;
	TestView view(1);
	Ref<ToastMessage> toast = queue.push("Loading 10 %", ToastMessage::PRIORITY_NORMAL, 0.5);
	Ref<ToastMessage> other = queue.push("Rain");
	queue.frames(4);
	toast->set_text("Loading 90 %");
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "Loading 90 %" }));

	toast->set_duration(TimeSpan::from_seconds(1)); // Starts the time again.
	queue.frames(8);
	CHECK(shown() == PackedStringArray({ "Loading 90 %" }));

	other->set_priority(ToastMessage::PRIORITY_HIGH);
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "Rain" }));

	// Without text and title there is nothing to show. An empty text for a moment does no harm.
	other->set_text("");
	other->set_text("Snow");
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "Snow" }));
	take_signals();
	other->set_text("");
	queue.frames(1);
	CHECK(take_signals()[0] == "closed  2");
	CHECK_FALSE(queue.server->close_toast(other));
}

TEST_CASE("[ToastServer] REQ-11: a script closes one toast or all and holds the queue") {
	Queue queue;
	TestView view(2);
	queue.push("A", ToastMessage::PRIORITY_NORMAL, 0.5);
	Ref<ToastMessage> b = queue.push("B");
	queue.push("C");
	queue.frames(2);
	CHECK(queue.server->close_toast(b));
	CHECK_FALSE(queue.server->close_toast(b));
	CHECK_FALSE(queue.server->close_toast(Ref<ToastMessage>()));
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "A", "C" }));
	take_signals();

	queue.server->set_paused(true);
	CHECK(queue.server->is_paused());
	queue.push("D");
	queue.frames(20);
	CHECK(view.drawn.is_empty());
	CHECK(shown() == PackedStringArray({ "A", "C" })); // They come back.
	CHECK(waiting() == PackedStringArray({ "D" }));
	queue.server->set_paused(false);
	queue.frames(1);
	CHECK(view.drawn == PackedStringArray({ "A", "C" }));
	CHECK(take_signals().is_empty());

	queue.server->close_all_toasts();
	queue.frames(1);
	CHECK(view.drawn.is_empty());
	CHECK(take_signals() == PackedStringArray({ "closed A 2", "closed C 2", "closed D 2" }));
}

TEST_CASE("[ToastServer] REQ-14: toasts survive the change of the scene, the last view shows them") {
	Queue queue;
	{
		TestView old_scene;
		queue.push("Rain", ToastMessage::PRIORITY_NORMAL, 0.5);
		queue.frames(3); // 0.3 seconds left.
	}
	queue.frames(5);
	TestView new_scene;
	queue.frames(1); // 0.2 seconds left.
	CHECK(new_scene.drawn == PackedStringArray({ "Rain" }));
	{
		TestView on_top;
		queue.frames(1);
		CHECK(on_top.drawn == PackedStringArray({ "Rain" }));
		CHECK(new_scene.drawn.is_empty());
	}
	queue.server->set_paused(true);
	queue.server->set_paused(false);
	queue.server->process(0);
	CHECK(new_scene.drawn == PackedStringArray({ "Rain" }));
	queue.frames(1);
	CHECK(new_scene.drawn.is_empty());
	CHECK(take_signals() == PackedStringArray({ "shown Rain", "closed Rain 0" }));
}

TEST_CASE("[ToastServer] REQ-19: the signals tell when a toast comes, repeats and goes, and why") {
	Queue queue;
	TestView view(1);
	queue.server->set_max_waiting_count(1);
	Ref<ToastMessage> a = queue.push("A");
	queue.push("A");
	queue.push("B");
	queue.push("C");
	CHECK(take_signals().is_empty()); // Only at the end of the frame.
	queue.frames(1);
	CHECK(take_signals() == PackedStringArray({ "shown A", "closed B 3", "repeated A 2" }));
	queue.server->close_toast_by_player(a);
	queue.frames(1);
	CHECK(take_signals() == PackedStringArray({ "closed A 1", "shown C" }));
}

#ifdef THREADS_ENABLED
static void push_from_thread(void *p_userdata) {
	for (int i = 0; i < 10; i++) {
		ToastServer::get_singleton()->push_text(vformat("Thread %d", i));
	}
	ToastServer::get_singleton()->push_text("Thread 0");
}

TEST_CASE("[ToastServer] REQ-23: another thread can send toasts") {
	Queue queue;
	TestView view(3);
	Thread thread;
	thread.start(push_from_thread, nullptr);
	for (int i = 0; i < 10; i++) {
		queue.server->process(0);
	}
	thread.wait_to_finish();
	queue.server->process(0);
	CHECK(shown() == PackedStringArray({ "Thread 0", "Thread 1", "Thread 2" }));
	CHECK(waiting().size() == 7);
	const Ref<ToastMessage> first = queue.server->get_shown_toasts()[0];
	CHECK(queue.server->get_repeat_count(first) == 2);
}

static void push_many_from_thread(void *p_userdata) {
	for (int i = 0; i < 2000; i++) {
		ToastServer::get_singleton()->push_text(vformat("Loading %d %%", i % 50));
	}
}

// The main thread writes the texts that the other thread compares with. Without a lock around both this can crash.
TEST_CASE("[ToastServer] REQ-23: a toast that shows can change while another thread sends") {
	Queue queue;
	TestView view(1);
	Ref<ToastMessage> progress = queue.push("Loading");
	queue.server->process(0);
	Ref<ImageTexture> picture;
	picture.instantiate();

	Thread thread;
	thread.start(push_many_from_thread, nullptr);
	for (int i = 0; i < 2000; i++) {
		progress->set_text(vformat("Loading %d %%", i % 50));
		progress->set_title(i % 2 ? "Farm" : "");
		progress->set_icon(i % 3 ? picture : Ref<ImageTexture>());
		if (i % 10 == 0) {
			queue.server->process(0);
		}
	}
	thread.wait_to_finish();
	progress->set_text("Ready");
	queue.server->process(0);
	CHECK(shown() == PackedStringArray({ "Ready" }));
	CHECK(view.drawn == PackedStringArray({ "Ready" }));
	CHECK(waiting().size() <= 20);
}
#endif // THREADS_ENABLED

TEST_CASE("[ToastServer] REQ-24: invalid input gives an error and changes nothing") {
	Queue queue;
	TestView view;
	Ref<ToastMessage> blank;
	blank.instantiate();
	ERR_PRINT_OFF;
	CHECK(queue.server->push_text("").is_null());
	CHECK(queue.server->push_text("Rain", ToastMessage::KIND_MAX).is_null());
	CHECK(queue.server->push_text("Rain", ToastMessage::Kind(-1)).is_null());
	CHECK(queue.server->push_toast(blank).is_null());
	CHECK(queue.server->push_toast(Ref<ToastMessage>()).is_null());
	queue.server->set_default_duration(TimeSpan());
	queue.server->set_default_duration(TimeSpan::from_seconds(-4));
	queue.server->set_max_waiting_count(-1);
	ERR_PRINT_ON;
	CHECK(queue.server->get_default_duration() == TimeSpan::from_seconds(4));
	CHECK(queue.server->get_max_waiting_count() == 20);
	queue.frames(1);
	CHECK(shown().is_empty());
	CHECK(take_signals().is_empty());

	blank->set_title("Only a title");
	CHECK(queue.server->push_toast(blank) == blank);
}

TEST_CASE("[ToastServer] REQ-24: a missing view gives one warning after 3 seconds") {
	Queue queue;
	queue.push("Rain");
	ErrorDetector detector;
	ERR_PRINT_OFF;
	queue.frames(29);
	CHECK_FALSE(detector.has_error);
	queue.frames(1);
	CHECK(detector.has_error);
	detector.clear();
	queue.frames(60);
	CHECK_FALSE(detector.has_error);
	ERR_PRINT_ON;
	CHECK(waiting() == PackedStringArray({ "Rain" })); // It still waits.
}

TEST_CASE("[ToastServer] REQ-24: a missing view gives the warning also if no toast may wait") {
	Queue queue;
	queue.server->set_max_waiting_count(0);
	queue.push("Rain");
	ErrorDetector detector;
	ERR_PRINT_OFF;
	queue.frames(1);
	CHECK(waiting().is_empty());
	CHECK(take_signals() == PackedStringArray({ "closed Rain 3" }));
	queue.frames(28);
	CHECK_FALSE(detector.has_error);
	queue.frames(1);
	CHECK(detector.has_error);
	detector.clear();
	queue.push("Snow");
	queue.frames(60);
	CHECK_FALSE(detector.has_error); // Once.
	ERR_PRINT_ON;
}

TEST_CASE("[ToastServer] REQ-24: a view that comes in time prevents the warning about a dropped toast") {
	Queue queue;
	queue.server->set_max_waiting_count(0);
	queue.push("Rain");
	ErrorDetector detector;
	ERR_PRINT_OFF;
	queue.frames(20);
	{
		TestView view;
		queue.frames(1);
	}
	queue.frames(60);
	ERR_PRINT_ON;
	CHECK_FALSE(detector.has_error);
}

} // namespace TestToastServer
