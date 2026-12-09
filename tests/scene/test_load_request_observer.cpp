/**************************************************************************/
/*  test_load_request_observer.cpp                                        */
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

TEST_FORCE_LINK(test_load_request_observer)

#include "core/config/engine.h"
#include "core/object/message_queue.h"
#include "scene/2d/line_2d.h"
#include "scene/2d/path_2d.h"
#include "scene/gui/label.h"
#include "scene/gui/progress_bar.h"
#include "scene/main/load_request_observer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/transition_screen.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"

namespace TestLoadRequestObserver {

static LoadRequestObserver *_observe(Node *p_target, const Ref<LoadRequest> &p_request) {
	LoadRequestObserver *observer = memnew(LoadRequestObserver);
	p_target->add_child(observer); // An empty target is the parent.
	observer->set_progress(p_request);
	return observer;
}

static void _flush() {
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][LoadRequestObserver] A ProgressBar follows the ratio on events, indeterminate from the current step") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	ProgressBar *bar = memnew(ProgressBar);
	root->add_child(bar);
	bar->set_value(30.0);

	Ref<LoadRequest> request;
	request.instantiate();
	const Ref<LoadRequest> server = request->add_custom("server", 1);
	const Ref<LoadRequest> assets = request->add_custom("assets", 3);
	server->set_indeterminate(true);
	LoadRequestObserver *observer = _observe(bar, request);
	CHECK(observer->get_target_node() == bar);
	CHECK(observer->get_shown_request() == request);
	CHECK(bar->get_value() == doctest::Approx(0.0)); // Idle: empty.

	SIGNAL_WATCH(observer, "updated");
	request->start();
	CHECK(bar->is_indeterminate()); // The current step waits for the server.
	server->complete_unit();
	assets->complete_unit();
	CHECK(bar->get_value() == doctest::Approx(0.0)); // Nothing before the flush: no polling.
	_flush();
	CHECK(bar->get_value() == doctest::Approx(50.0));
	CHECK_FALSE(bar->is_indeterminate());
	Array updates;
	updates.push_back(Array({ request }));
	updates.push_back(Array({ request }));
	SIGNAL_CHECK("updated", updates); // `started`, then one `changed` for the flush.

	assets->complete_unit(2);
	_flush();
	CHECK(request->is_finished());
	CHECK(bar->get_value() == doctest::Approx(100.0));
	SIGNAL_UNWATCH(observer, "updated");

	// A replaced request is not observed any more.
	Ref<LoadRequest> other;
	other.instantiate();
	other->add_custom("only", 2);
	observer->set_progress(other);
	CHECK(bar->get_value() == doctest::Approx(0.0));
	request->set_status_text("Done");
	_flush();
	CHECK(bar->get_value() == doctest::Approx(0.0));

	memdelete(bar);
}

TEST_CASE("[SceneTree][LoadRequestObserver] Text format, no 0 / 0, status, percent and one step") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	Label *label = memnew(Label);
	root->add_child(label);
	label->set_text("Designed text");

	Ref<LoadRequest> request;
	request.instantiate();
	LoadRequestObserver *observer = _observe(label, request);
	CHECK(observer->get_text_format() == "{completed} / {total}");
	CHECK(label->get_text().is_empty()); // The total is not known yet.

	const Ref<LoadRequest> files = request->add_custom("files", 4);
	files->set_status_text("Streaming assets");
	request->start();
	files->complete_unit();
	_flush();
	CHECK(label->get_text() == "1 / 4");
	observer->set_text_format("{status}: {percent} %");
	CHECK(label->get_text() == "Streaming assets: 25 %");

	// One step instead of the whole request; a step that is added later is found on the next change.
	observer->set_step("world");
	CHECK(observer->get_shown_request().is_null());
	CHECK(label->get_text().is_empty());
	const Ref<LoadRequest> world = request->add_custom("world", 2);
	world->set_status_text("Building the world");
	world->complete_unit();
	_flush();
	CHECK(observer->get_shown_request() == world);
	CHECK(label->get_text() == "Building the world: 50 %");
	files->complete_unit(3);
	world->complete_unit();
	_flush();
	CHECK(request->is_finished());

	// A queue popup: no counts, only the status; shown although the total is 0.
	Ref<LoadRequest> queue;
	queue.instantiate();
	queue->set_indeterminate(true);
	queue->set_status_text("Place in queue: 642");
	observer->set_step(StringName());
	observer->set_text_format("{status}");
	observer->set_progress(queue);
	CHECK(label->get_text() == "Place in queue: 642");
	observer->set_text_format("{completed} of {total}");
	CHECK(label->get_text().is_empty());

	memdelete(label);
}

TEST_CASE("[SceneTree][LoadRequestObserver] Visible while running: hidden when idle and finished, shown again on start") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	Control *spinner = memnew(Control); // No text and no ratio: DISPLAY_AUTO shows the visibility.
	root->add_child(spinner);

	Ref<LoadRequest> streaming;
	streaming.instantiate();
	streaming->set_keep_finished_steps(false);
	LoadRequestObserver *observer = _observe(spinner, streaming);
	CHECK_FALSE(spinner->is_visible());

	const Ref<LoadRequest> chunk = streaming->add_custom("chunk", 1);
	streaming->start();
	CHECK(spinner->is_visible()); // `started` arrives at once.
	chunk->complete_unit();
	_flush();
	CHECK(streaming->is_finished());
	CHECK_FALSE(spinner->is_visible());

	const Ref<LoadRequest> next = streaming->add_custom("chunk", 1);
	streaming->start();
	CHECK(spinner->is_visible());
	next->complete_unit();
	_flush();
	CHECK_FALSE(spinner->is_visible());

	// An explicit display that the target cannot show is a configuration warning.
	observer->set_display(LoadRequestObserver::DISPLAY_RATIO);
	CHECK(observer->get_configuration_warnings().size() == 1);
	observer->set_display(LoadRequestObserver::DISPLAY_VISIBLE_WHILE_RUNNING);
	CHECK(observer->get_configuration_warnings().is_empty());

	memdelete(spinner);
}

TEST_CASE("[SceneTree][LoadRequestObserver] A Line2D shows the first part of its points, a PathFollow2D its progress ratio") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	Line2D *route = memnew(Line2D);
	Vector<Vector2> points;
	points.push_back(Vector2(0, 0));
	points.push_back(Vector2(10, 0));
	points.push_back(Vector2(10, 10));
	route->set_points(points);
	root->add_child(route);

	Ref<LoadRequest> request;
	request.instantiate();
	const Ref<LoadRequest> files = request->add_custom("files", 4);
	LoadRequestObserver *observer = _observe(route, request);
	CHECK(route->get_point_count() == 1); // Nothing loaded: only the start point.
	request->start();
	files->complete_unit();
	_flush();
	REQUIRE(route->get_point_count() == 2);
	CHECK(route->get_point_position(1).is_equal_approx(Vector2(5, 0)));
	files->complete_unit(2);
	_flush();
	REQUIRE(route->get_point_count() == 3);
	CHECK(route->get_point_position(2).is_equal_approx(Vector2(10, 5)));
	route->remove_child(observer);
	CHECK(route->get_points() == points); // Leaving the tree gives the line its points back.
	route->add_child(observer);
	REQUIRE(route->get_point_count() == 3);

	// Points set by a script while the line is cut are the new full points.
	Vector<Vector2> longer = points;
	longer.push_back(Vector2(10, 20));
	route->set_points(longer);
	request->set_status_text("Still loading"); // Any change cuts the line again: 3 of 4 units of 30 length.
	_flush();
	REQUIRE(route->get_point_count() == 4);
	CHECK(route->get_point_position(3).is_equal_approx(Vector2(10, 12.5)));

	// A display other than the ratio gives the line its points back.
	observer->set_display(LoadRequestObserver::DISPLAY_VISIBLE_WHILE_RUNNING);
	CHECK(route->get_points() == longer);
	observer->set_display(LoadRequestObserver::DISPLAY_AUTO);
	CHECK(route->get_point_count() == 4);

	// So does another target.
	Node2D *other = memnew(Node2D);
	root->add_child(other);
	observer->set_target(observer->get_path_to(other));
	CHECK(route->get_points() == longer);
	memdelete(other);
	memdelete(route);

	Path2D *path = memnew(Path2D);
	Ref<Curve2D> curve;
	curve.instantiate();
	curve->add_point(Vector2(0, 0));
	curve->add_point(Vector2(100, 0));
	path->set_curve(curve);
	PathFollow2D *ship = memnew(PathFollow2D);
	CHECK(ship->has_loop()); // The default: a finished request must not wrap the ship to the start.
	path->add_child(ship);
	root->add_child(path);
	_observe(ship, request);
	CHECK(ship->get_progress_ratio() == doctest::Approx(0.75));
	files->complete_unit();
	_flush();
	CHECK(ship->get_progress_ratio() == doctest::Approx(1.0));
	CHECK(ship->get_progress() == doctest::Approx(100.0));
	memdelete(path);
}

TEST_CASE("[SceneTree][LoadRequestObserver] Smoothing moves the ratio over time and processes only while it moves") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	ProgressBar *bar = memnew(ProgressBar);
	root->add_child(bar);
	Ref<LoadRequest> request;
	request.instantiate();
	const Ref<LoadRequest> files = request->add_custom("files", 2);
	LoadRequestObserver *observer = _observe(bar, request);
	observer->set_smoothing(1.0);
	CHECK_FALSE(observer->is_processing_internal());

	request->start();
	files->complete_unit();
	_flush();
	CHECK(observer->is_processing_internal());
	CHECK(bar->get_value() == doctest::Approx(0.0));
	SceneTree::get_singleton()->process(0.5);
	CHECK(bar->get_value() == doctest::Approx(25.0));
	SceneTree::get_singleton()->process(0.6);
	CHECK(bar->get_value() == doctest::Approx(50.0));
	CHECK_FALSE(observer->is_processing_internal());

	// Leaving the tree while the ratio moves: back in the tree, the bar shows the ratio at once.
	files->complete_unit();
	_flush();
	SceneTree::get_singleton()->process(0.5);
	CHECK(bar->get_value() == doctest::Approx(75.0));
	bar->remove_child(observer);
	CHECK_FALSE(observer->is_processing_internal());
	bar->add_child(observer);
	CHECK(bar->get_value() == doctest::Approx(100.0));
	CHECK_FALSE(observer->is_processing_internal());

	// A lower ratio (another request, a new run) is shown at once.
	request->cancel();
	observer->set_progress(Ref<LoadRequest>());
	CHECK(bar->get_value() == doctest::Approx(0.0));
	CHECK_FALSE(observer->is_processing_internal());
	memdelete(bar);
}

TEST_CASE("[SceneTree][LoadRequestObserver] Running transition: the request of the TransitionScreen it belongs to") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	LoadingScreen *screen = memnew(LoadingScreen);
	ProgressBar *bar = memnew(ProgressBar);
	screen->add_child(bar);
	LoadRequestObserver *observer = memnew(LoadRequestObserver);
	observer->set_source(LoadRequestObserver::SOURCE_RUNNING_TRANSITION);
	bar->add_child(observer);
	CHECK(observer->get_progress().is_null()); // Not in the tree yet.
	root->add_child(screen); // Not processed in this test: the transition does not start.
	CHECK(observer->get_progress() == screen->get_load_progress()); // The live request of the screen, no snapshot.
	// The bar follows the events of that request directly.
	const Ref<LoadRequest> custom = screen->get_load_progress()->add_custom(SNAME("server"), 2);
	screen->get_load_progress()->start();
	custom->complete_unit();
	MessageQueue::get_singleton()->flush();
	CHECK(bar->get_value() == doctest::Approx(50.0));
	CHECK(observer->get_progress() == screen->get_load_progress());
	observer->set_source(LoadRequestObserver::SOURCE_PROPERTY);
	CHECK(observer->get_progress().is_null()); // The request of the screen is not observed any more.

	// Setting a request updates the target and emits `updated` at once.
	Ref<LoadRequest> request;
	request.instantiate();
	SIGNAL_WATCH(observer, "updated");
	observer->set_progress(request);
	Array updates;
	updates.push_back(Array({ request }));
	SIGNAL_CHECK("updated", updates);
	SIGNAL_UNWATCH(observer, "updated");
	memdelete(screen);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][LoadRequestObserver] The editor shows the preview on the target, but never saves or forces it") {
	Engine::get_singleton()->set_editor_hint(true);
	SceneTree *tree = SceneTree::get_singleton();
	Node *scene = memnew(Node);
	tree->get_root()->add_child(scene);
	tree->set_edited_scene_root(scene);

	ProgressBar *bar = memnew(ProgressBar);
	bar->set_value(30.0);
	scene->add_child(bar);
	LoadRequestObserver *bar_observer = memnew(LoadRequestObserver);
	bar->add_child(bar_observer);
	Label *label = memnew(Label);
	label->set_text("Designed text");
	scene->add_child(label);
	LoadRequestObserver *label_observer = memnew(LoadRequestObserver);
	label->add_child(label_observer);
	Line2D *route = memnew(Line2D);
	route->add_point(Vector2(0, 0));
	route->add_point(Vector2(10, 0));
	scene->add_child(route);
	LoadRequestObserver *route_observer = memnew(LoadRequestObserver);
	route->add_child(route_observer);
	Control *popup = memnew(Control);
	popup->hide();
	scene->add_child(popup);
	popup->add_child(memnew(LoadRequestObserver));

	CHECK(bar->get_value() == doctest::Approx(60.0));
	CHECK(label->get_text() == "6 / 10");
	label_observer->set_text_format("{status} {percent} %");
	CHECK(label->get_text() == "Loading 60 %");
	label_observer->set_preview_status_text("Building the world");
	bar_observer->set_preview_ratio(0.25f);
	CHECK(bar->get_value() == doctest::Approx(25.0));
	CHECK(label->get_text() == "Building the world 60 %");
	CHECK(route->get_point_count() == 2); // The points the user draws stay whole.
	CHECK(route_observer->get_configuration_warnings().is_empty());
	CHECK_FALSE(popup->is_visible()); // A node the user hid stays hidden.

	// The scene is saved with the values of the user, then the preview comes back.
	scene->propagate_notification(Node::NOTIFICATION_EDITOR_PRE_SAVE);
	CHECK(bar->get_value() == doctest::Approx(30.0));
	CHECK(label->get_text() == "Designed text");
	scene->propagate_notification(Node::NOTIFICATION_EDITOR_POST_SAVE);
	CHECK(bar->get_value() == doctest::Approx(25.0));
	CHECK(label->get_text() == "Building the world 60 %");

	// A text the user types over the preview is the one that is saved.
	label->set_text("Typed");
	scene->propagate_notification(Node::NOTIFICATION_EDITOR_PRE_SAVE);
	CHECK(label->get_text() == "Typed");
	scene->propagate_notification(Node::NOTIFICATION_EDITOR_POST_SAVE);

	// A deleted observer gives the target its value back.
	memdelete(bar_observer);
	CHECK(bar->get_value() == doctest::Approx(30.0));
	memdelete(label_observer);
	CHECK(label->get_text() == "Typed");

	tree->set_edited_scene_root(nullptr);
	Engine::get_singleton()->set_editor_hint(false);
	memdelete(scene);
}

TEST_CASE("[SceneTree][LoadRequestObserver] A running project writes no preview") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	Label *label = memnew(Label);
	label->set_text("Designed text");
	root->add_child(label);
	LoadRequestObserver *observer = memnew(LoadRequestObserver);
	observer->set_text_format("{status}");
	label->add_child(observer);
	CHECK(label->get_text().is_empty()); // No request: idle, not the preview status.
	memdelete(label);
}
#endif // TOOLS_ENABLED

} // namespace TestLoadRequestObserver
