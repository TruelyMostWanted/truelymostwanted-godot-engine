/**************************************************************************/
/*  test_toast_view.cpp                                                   */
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

TEST_FORCE_LINK(test_toast_view)

#ifndef ADVANCED_GUI_DISABLED

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/script_instance.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/toast_view.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/style_box_flat.h"
#include "servers/settings/accessibility_color_scheme.h"
#include "servers/settings/accessibility_settings_server.h"
#include "servers/tts/tts_persona.h"
#include "servers/tts/tts_server.h"
#include "tests/display_server_mock.h"
#include "tests/test_tools.h"

namespace TestToastView {

static const int64_t FRAME = 100'000; // The longest time that one frame counts, 0.1 seconds.

// An empty queue, full motion, and views of 600 x 400 pixels in the root window.
struct Stage {
	ToastServer *server = ToastServer::get_singleton();
	AccessibilitySettingsServer *accessibility = AccessibilitySettingsServer::get_singleton();
	Window *root = SceneTree::get_singleton()->get_root();
	LocalVector<ToastView *> views;

	ToastView *add_view(const Size2 &p_size = Size2(600, 400)) {
		ToastView *view = memnew(ToastView);
		view->set_anchors_preset(Control::PRESET_TOP_LEFT);
		view->set_size(p_size);
		root->add_child(view);
		views.push_back(view);
		MessageQueue::get_singleton()->flush();
		return view;
	}

	Ref<ToastMessage> push(const String &p_text, ToastMessage::Kind p_kind = ToastMessage::KIND_INFO) {
		return server->push_text(p_text, p_kind);
	}

	void frame() {
		server->process(FRAME);
		MessageQueue::get_singleton()->flush();
	}

	// The next frame, with every fade and slide at its end.
	void settle() {
		frame();
		for (ToastView *view : views) {
			view->advance_animations(1.0);
		}
		MessageQueue::get_singleton()->flush();
		SceneTree::get_singleton()->process(0.0); // Frees what has gone.
	}

	void reset() {
		server->set_default_duration(TimeSpan::from_seconds(4));
		server->set_max_waiting_count(20);
		server->set_paused(false);
		server->finish();
	}

	Stage() {
		reset();
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", false);
		accessibility->set_reduce_motion(false);
	}

	~Stage() {
		for (ToastView *view : views) {
			memdelete(view);
		}
		accessibility->set_reduce_motion(false);
		accessibility->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_DEFAULT);
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", true);
		reset();
	}
};

// The toasts on the screen, in the order of their places.
static LocalVector<Control *> toasts_of(const ToastView *p_view) {
	LocalVector<Control *> result;
	for (int i = 0; i < p_view->get_child_count(true); i++) {
		ToastViewItem *item = Object::cast_to<ToastViewItem>(p_view->get_child(i, true));
		if (item && item->is_visible() && !item->is_queued_for_deletion()) {
			result.push_back(item);
		}
	}
	return result;
}

static LocalVector<Label *> labels_of(const Node *p_node) {
	LocalVector<Label *> result;
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Label *label = Object::cast_to<Label>(p_node->get_child(i));
		if (label && label->is_visible()) {
			result.push_back(label);
		}
		for (Label *child : labels_of(p_node->get_child(i))) {
			result.push_back(child);
		}
	}
	return result;
}

static TextureRect *icon_of(const Control *p_toast) {
	return Object::cast_to<TextureRect>(p_toast->get_child(0)->get_child(0)->get_child(0));
}

static int click_count = 0;

static void count_click() {
	click_count++;
}

// Stands for a script with `_create_toast_control`.
class LookScriptInstance : public ScriptInstance {
public:
	PackedStringArray made; // The text of each toast that it was called for.
	Control *look_with_parent = nullptr; // Returned instead of a new control.

	bool set(const StringName &p_name, const Variant &p_value) override { return false; }
	bool get(const StringName &p_name, Variant &r_ret) const override { return false; }
	void get_property_list(List<PropertyInfo> *r_properties) const override {}
	Variant::Type get_property_type(const StringName &p_name, bool *r_is_valid) const override { return Variant::NIL; }
	void validate_property(PropertyInfo &p_property) const override {}
	bool property_can_revert(const StringName &p_name) const override { return false; }
	bool property_get_revert(const StringName &p_name, Variant &r_ret) const override { return false; }
	void get_method_list(List<MethodInfo> *r_list) const override {}
	bool has_method(const StringName &p_method) const override { return p_method == StringName("_create_toast_control"); }
	Variant callp(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error) override {
		if (!has_method(p_method)) {
			r_error.error = Callable::CallError::CALL_ERROR_INVALID_METHOD;
			return Variant();
		}
		r_error.error = Callable::CallError::CALL_OK;
		const Ref<ToastMessage> toast = *p_args[0];
		made.push_back(toast->get_text());
		if (look_with_parent) {
			return look_with_parent;
		}
		Control *look = memnew(Control);
		look->set_custom_minimum_size(Size2(0, toast->get_text().begins_with("Tall") ? 90 : 50));
		return look;
	}
	void notification(int p_notification, bool p_reversed = false) override {}
	Script *get_script() const override { return nullptr; }
	const Variant get_rpc_config() const override { return Variant(); }
	ScriptLanguage *get_language() override { return nullptr; }
};

static Rect2 rect_of(const Control *p_toast) {
	return Rect2(p_toast->get_position(), p_toast->get_size());
}

TEST_CASE("[SceneTree][ToastView] The start values, and invalid input changes nothing") {
	Stage stage;
	ToastView *view = memnew(ToastView);
	CHECK(view->get_horizontal_alignment() == HORIZONTAL_ALIGNMENT_RIGHT);
	CHECK(view->get_vertical_alignment() == VERTICAL_ALIGNMENT_TOP);
	CHECK(view->get_max_visible_count() == 3);
	CHECK(view->is_closable());
	CHECK(view->get_process_mode() == Node::PROCESS_MODE_ALWAYS);
	CHECK(view->get_mouse_filter() == Control::MOUSE_FILTER_IGNORE);
	CHECK(view->get_anchor(SIDE_RIGHT) == 1);
	CHECK(view->get_anchor(SIDE_BOTTOM) == 1);

	ERR_PRINT_OFF;
	view->set_horizontal_alignment(HorizontalAlignment(4));
	view->set_vertical_alignment(VerticalAlignment(-1));
	view->set_max_visible_count(0);
	ERR_PRINT_ON;
	CHECK(view->get_horizontal_alignment() == HORIZONTAL_ALIGNMENT_RIGHT);
	CHECK(view->get_vertical_alignment() == VERTICAL_ALIGNMENT_TOP);
	CHECK(view->get_max_visible_count() == 3);
	memdelete(view);
}

TEST_CASE("[SceneTree][ToastView] REQ-16: the alignment gives the place, the oldest toast is next to the edge") {
	Stage stage;
	ToastView *view = stage.add_view();
	stage.push("Rain tomorrow");
	stage.push("Game saved");
	stage.settle();

	LocalVector<Control *> toasts = toasts_of(view);
	REQUIRE(toasts.size() == 2);
	CHECK(labels_of(toasts[0])[0]->get_text() == "Rain tomorrow");
	CHECK(rect_of(toasts[0]) == Rect2(184, 16, 400, 40));
	CHECK(rect_of(toasts[1]) == Rect2(184, 62, 400, 40));

	view->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	CHECK(toasts[0]->get_position() == Point2(16, 16));
	view->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	CHECK(toasts[0]->get_position() == Point2(100, 16));
	view->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_FILL);
	CHECK(rect_of(toasts[0]) == Rect2(16, 16, 568, 40));

	view->set_vertical_alignment(VERTICAL_ALIGNMENT_BOTTOM);
	CHECK(toasts[0]->get_position() == Point2(16, 344));
	CHECK(toasts[1]->get_position() == Point2(16, 298));
	view->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	CHECK(toasts[0]->get_position() == Point2(16, 157));
	CHECK(toasts[1]->get_position() == Point2(16, 203));
	view->set_vertical_alignment(VERTICAL_ALIGNMENT_FILL);
	CHECK(toasts[0]->get_position() == Point2(16, 16));
}

TEST_CASE("[SceneTree][ToastView] REQ-16: a small room shows fewer toasts, at least one") {
	Stage stage;
	ToastView *view = stage.add_view(Size2(600, 118)); // Two toasts, one gap and the margins.
	stage.push("One");
	stage.push("Two");
	stage.push("Three");
	stage.settle();
	CHECK(toasts_of(view).size() == 2);
	CHECK(stage.server->get_waiting_toasts().size() == 1);

	view->set_size(Size2(600, 117));
	stage.settle();
	CHECK(toasts_of(view).size() == 1);

	view->set_size(Size2(600, 400));
	stage.settle();
	CHECK(toasts_of(view).size() == 3);
	view->set_max_visible_count(1);
	stage.settle();
	CHECK(toasts_of(view).size() == 1);
	CHECK(view->get_configuration_warnings().is_empty());

	view->set_size(Size2(40, 20));
	stage.settle();
	LocalVector<Control *> toasts = toasts_of(view);
	REQUIRE(toasts.size() == 1);
	CHECK(rect_of(toasts[0]) == Rect2(-120, 0, 160, 40));
	const PackedStringArray warnings = view->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "The control is 40 x 20. A toast needs at least 160 x 40. Make it larger, or set its anchors to \"Full Rect\".");
}

TEST_CASE("[ToastView] REQ-16: toasts stay out of the notch") {
	const Rect2 room(0, 0, 600, 400);
	const Rect2 safe(0, 100, 1000, 900);
	CHECK(ToastView::get_safe_part(room, Transform2D(), safe) == Rect2(0, 100, 600, 300));
	CHECK(ToastView::get_safe_part(room, Transform2D(0, Point2(0, 60)), safe) == Rect2(0, 40, 600, 360));
	CHECK(ToastView::get_safe_part(room, Transform2D(0, Size2(2, 2), 0, Point2()), safe) == Rect2(0, 50, 500, 350));
	CHECK(ToastView::get_safe_part(room, Transform2D(), Rect2(700, 0, 10, 10)) == room);
	CHECK(ToastView::get_safe_part(room, Transform2D(), Rect2()) == room);
}

TEST_CASE("[SceneTree][ToastView] REQ-12, REQ-13: a click closes a toast, the focus stays") {
	Stage stage;
	Button *behind = memnew(Button); // The game behind the toast.
	behind->set_focus_mode(Control::FOCUS_NONE);
	behind->set_position(Point2(200, 10));
	behind->set_size(Size2(300, 60));
	behind->connect(SceneStringName(pressed), callable_mp_static(&count_click));
	stage.root->add_child(behind);
	click_count = 0;
	ToastView *view = stage.add_view();
	Button *button = memnew(Button);
	stage.root->add_child(button);
	button->grab_focus();
	stage.push("Rain tomorrow");
	stage.settle();
	const Point2 on_toast(300, 36);

	SUBCASE("A click closes") {
		SEND_GUI_MOUSE_BUTTON_EVENT(on_toast, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		CHECK(button->has_focus());
		CHECK(stage.server->get_shown_toasts().size() == 1);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(on_toast, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		stage.settle();
		CHECK(toasts_of(view).is_empty());
		CHECK(click_count == 0);
	}
	SUBCASE("Released beside the toast, it stays") {
		SEND_GUI_MOUSE_BUTTON_EVENT(on_toast, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2(300, 300), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		stage.settle();
		CHECK(toasts_of(view).size() == 1);
	}
	SUBCASE("Not closable, the click goes through") {
		view->set_closable(false);
		CHECK_FALSE(view->is_closable());
		SEND_GUI_MOUSE_BUTTON_EVENT(on_toast, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(on_toast, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		stage.settle();
		CHECK(toasts_of(view).size() == 1);
		CHECK(click_count == 1);
	}
	SUBCASE("A tap closes") {
		SEND_GUI_TOUCH_EVENT(on_toast, true, false);
		CHECK(stage.server->get_shown_toasts().size() == 1);
		SEND_GUI_TOUCH_EVENT(on_toast, false, false);
		stage.settle();
		CHECK(toasts_of(view).is_empty());
		CHECK(click_count == 0);
	}
	SUBCASE("A finger that slides off the toast does not close it") {
		SEND_GUI_TOUCH_EVENT(on_toast, true, false);
		SEND_GUI_TOUCH_EVENT(Point2(300, 300), false, false);
		stage.settle();
		CHECK(toasts_of(view).size() == 1);
	}
	SUBCASE("A finger that left the screen does not stop the time") {
		// The mouse event that a touch gives stays at the last place of the finger.
		Ref<InputEventMouseMotion> motion;
		motion.instantiate();
		motion->set_position(on_toast);
		motion->set_device(InputEvent::DEVICE_ID_EMULATION);
		ERR_PRINT_OFF;
		_SEND_DISPLAYSERVER_EVENT(motion);
		MessageQueue::get_singleton()->flush();
		ERR_PRINT_ON;
		for (int i = 0; i < 50; i++) {
			stage.frame();
		}
		CHECK(stage.server->get_shown_toasts().is_empty());
	}
	SUBCASE("The time stands still while the mouse rests on it") {
		SEND_GUI_MOUSE_MOTION_EVENT(on_toast, MouseButtonMask::NONE, Key::NONE);
		for (int i = 0; i < 50; i++) {
			stage.frame();
		}
		CHECK(stage.server->get_shown_toasts().size() == 1);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2(300, 300), MouseButtonMask::NONE, Key::NONE);
		for (int i = 0; i < 50; i++) {
			stage.frame();
		}
		CHECK(stage.server->get_shown_toasts().is_empty());
	}

	CHECK(button->has_focus());
	SEND_GUI_MOUSE_MOTION_EVENT(Point2(300, 300), MouseButtonMask::NONE, Key::NONE);
	memdelete(button);
	memdelete(behind);
}

TEST_CASE("[SceneTree][ToastView] REQ-15: toasts move on in a paused game with a time scale of 0") {
	// Main::iteration() needs the whole engine: the time that it gives to the server is a check of the test project.
	Stage stage;
	ToastView *view = stage.add_view();
	const double time_scale = Engine::get_singleton()->get_time_scale();
	Engine::get_singleton()->set_time_scale(0.0);
	SceneTree::get_singleton()->set_pause(true);
	stage.push("Rain tomorrow");
	stage.settle();
	CHECK(toasts_of(view).size() == 1);
	CHECK(view->can_process());

	// Nothing moves any more, so the first frame that reaches the view switches its processing off.
	view->set_process_internal(true);
	SceneTree::get_singleton()->process(0.0);
	CHECK_FALSE(view->is_processing_internal());

	SceneTree::get_singleton()->set_pause(false);
	Engine::get_singleton()->set_time_scale(time_scale);
}

TEST_CASE("[SceneTree][ToastView] REQ-14: the view that became visible last shows the toasts") {
	Stage stage;
	ToastView *first = stage.add_view();
	stage.push("Rain tomorrow");
	stage.settle();
	CHECK(toasts_of(first).size() == 1);

	ToastView *second = stage.add_view();
	stage.settle();
	CHECK(toasts_of(first).is_empty());
	CHECK(toasts_of(second).size() == 1);

	second->hide();
	CHECK(toasts_of(second).is_empty());
	stage.settle();
	CHECK(toasts_of(first).size() == 1);

	second->show();
	stage.settle();
	CHECK(toasts_of(first).is_empty());
	CHECK(toasts_of(second).size() == 1);

	stage.root->remove_child(second);
	stage.settle();
	CHECK(toasts_of(first).size() == 1);
}

TEST_CASE("[SceneTree][ToastView] REQ-22: a toast fades in and slides 20 pixels, with less motion it only appears") {
	Stage stage;
	ToastView *view = stage.add_view();

	SUBCASE("Full motion") {
		Ref<ToastMessage> toast = stage.push("Rain tomorrow");
		stage.push("Game saved");
		stage.frame();
		LocalVector<Control *> toasts = toasts_of(view);
		REQUIRE(toasts.size() == 2);
		CHECK(toasts[0]->get_position() == Point2(184, 36));
		CHECK(toasts[0]->get_modulate().a == 0);
		view->advance_animations(0.1);
		CHECK(toasts[0]->get_modulate().a == doctest::Approx(0.5));
		CHECK(toasts[0]->get_position().y < 36);
		CHECK(toasts[0]->get_position().y > 16);
		view->advance_animations(0.1);
		CHECK(toasts[0]->get_position() == Point2(184, 16));
		CHECK(toasts[0]->get_modulate().a == 1);

		// It fades out, the other one moves up.
		stage.server->close_toast(toast);
		stage.frame();
		CHECK(toasts_of(view).size() == 2);
		CHECK(toasts[1]->get_position() == Point2(184, 62));
		view->advance_animations(0.2);
		CHECK(toasts_of(view).size() == 1);
		CHECK(toasts[1]->get_position() == Point2(184, 16));
	}
	SUBCASE("Less motion") {
		stage.accessibility->set_reduce_motion(true);
		Ref<ToastMessage> toast = stage.push("Rain tomorrow");
		stage.push("Game saved");
		stage.frame();
		LocalVector<Control *> toasts = toasts_of(view);
		REQUIRE(toasts.size() == 2);
		CHECK(toasts[0]->get_position() == Point2(184, 16));
		CHECK(toasts[0]->get_modulate().a == 1);
		stage.server->close_toast(toast);
		stage.frame();
		CHECK(toasts_of(view).size() == 1);
		CHECK(toasts[1]->get_position() == Point2(184, 16));
	}
}

TEST_CASE("[SceneTree][ToastView] REQ-25: a long text wraps and ends after max_text_lines, the title and the counter show") {
	Stage stage;
	ToastView *view = stage.add_view();
	const String long_text = String("The trader is back in the village. ").repeat(12);
	Ref<ToastMessage> toast = stage.push(long_text);
	stage.push(long_text);
	stage.settle();

	LocalVector<Control *> toasts = toasts_of(view);
	REQUIRE(toasts.size() == 1);
	LocalVector<Label *> labels = labels_of(toasts[0]);
	REQUIRE(labels.size() == 2);
	CHECK(labels[0]->get_max_lines_visible() == 3);
	CHECK(labels[0]->get_text_overrun_behavior() == TextServer::OVERRUN_TRIM_WORD_ELLIPSIS);
	CHECK(labels[1]->get_text() == "x2");
	const real_t three_lines = toasts[0]->get_size().y;
	CHECK(three_lines > 40);
	CHECK(toasts[0]->get_size().x == 400);

	view->add_theme_constant_override("max_text_lines", 0); // Counts as 1.
	stage.settle();
	CHECK(labels[0]->get_max_lines_visible() == 1);
	CHECK(toasts[0]->get_size().y == 40);

	toast->set_title("Market");
	toast->set_text("Open");
	stage.settle();
	labels = labels_of(toasts[0]);
	REQUIRE(labels.size() == 3);
	CHECK(labels[0]->get_text() == "Market");
	CHECK(labels[1]->get_text() == "Open");
	CHECK(toasts[0]->get_size().y > 40);
	CHECK(toasts[0]->get_size().y < three_lines);

	// A long title stays on one line and ends with dots.
	const Size2 short_title_size = toasts[0]->get_size();
	toast->set_title(long_text);
	stage.settle();
	CHECK(toasts[0]->get_size() == short_title_size);
	CHECK(labels[0]->get_text_overrun_behavior() == TextServer::OVERRUN_TRIM_WORD_ELLIPSIS);
	CHECK(labels[0]->get_size().x < 400);
	CHECK(labels[0]->get_character_bounds(long_text.length() - 2).get_end().x > labels[0]->get_size().x); // Would not fit.
}

TEST_CASE("[SceneTree][ToastView] REQ-25: right to left mirrors the place and the content") {
	Stage stage;
	ToastView *view = stage.add_view();
	stage.push("Game saved");
	stage.settle();
	LocalVector<Control *> toasts = toasts_of(view);
	REQUIRE(toasts.size() == 1);
	CHECK(icon_of(toasts[0])->get_global_position().x == 184 + 14); // The stripe and the margin.

	view->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
	view->set_position(Point2()); // The view itself moved to the right side of the window.
	stage.settle();
	CHECK(toasts[0]->get_position() == Point2(16, 16));
	CHECK(icon_of(toasts[0])->get_global_position().x == 16 + 400 - 14 - 24);
}

TEST_CASE("[SceneTree][ToastView] REQ-25: a new toast in right to left starts at its place") {
	Stage stage;
	ToastView *view = stage.add_view();
	view->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
	view->set_position(Point2()); // The view itself moved to the right side of the window.
	stage.push("Game saved");
	stage.frame();
	LocalVector<Control *> toasts = toasts_of(view);
	REQUIRE(toasts.size() == 1);
	const Control *look = Object::cast_to<Control>(toasts[0]->get_child(0));
	REQUIRE(look);
	CHECK(rect_of(look) == Rect2(0, 0, 400, 40)); // It fills the toast, nothing sticks out on the left.
	CHECK(look->get_global_position().x == 16);
}

TEST_CASE("[SceneTree][ToastView] REQ-3: each kind has its icon and color, a toast can bring its own") {
	Stage stage;
	ToastView *view = stage.add_view();
	view->set_max_visible_count(4);
	const char *icons[] = { "info", "success", "warning", "error" };
	const char *colors[] = { "info_color", "success_color", "warning_color", "error_color" };
	LocalVector<Ref<ToastMessage>> messages;
	for (int i = 0; i < 4; i++) {
		messages.push_back(stage.push(icons[i], ToastMessage::Kind(i)));
	}
	stage.settle();
	LocalVector<Control *> toasts = toasts_of(view);
	REQUIRE(toasts.size() == 4);
	for (int i = 0; i < 4; i++) {
		CHECK(icon_of(toasts[i])->get_texture().is_valid());
		CHECK(icon_of(toasts[i])->get_texture() == view->get_theme_icon(icons[i]));
		CHECK(icon_of(toasts[i])->get_self_modulate() == view->get_theme_color(colors[i]));
		CHECK(toasts[i]->get_accessibility_live() == (i == 3 ? AccessibilityServerEnums::LIVE_ASSERTIVE : AccessibilityServerEnums::LIVE_POLITE));
		CHECK(toasts[i]->get_accessibility_name() == icons[i]);
	}

	messages[0]->set_color(Color(1, 0, 1));
	stage.settle();
	CHECK(icon_of(toasts[0])->get_self_modulate() == Color(1, 0, 1));
	Ref<ImageTexture> picture;
	picture.instantiate();
	messages[0]->set_icon(picture);
	stage.settle();
	CHECK(icon_of(toasts[0])->get_texture() == picture);
	CHECK(icon_of(toasts[0])->get_self_modulate() == Color(1, 1, 1));
}

TEST_CASE("[SceneTree][ToastView] REQ-22: high contrast colors win over the color of the toast") {
	Stage stage;
	ToastView *view = stage.add_view();
	stage.push("Game saved", ToastMessage::KIND_SUCCESS)->set_color(Color(1, 0, 1));
	stage.settle();
	LocalVector<Control *> toasts = toasts_of(view);
	REQUIRE(toasts.size() == 1);
	CHECK(icon_of(toasts[0])->get_self_modulate() == Color(1, 0, 1));

	// The stripe has the same color as the icon.
	stage.accessibility->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_HIGH_CONTRAST_DARK);
	stage.settle();
	REQUIRE(stage.accessibility->get_active_color_scheme().is_valid());
	CHECK(icon_of(toasts[0])->get_self_modulate() == stage.accessibility->get_active_color_scheme()->get_ok_color());

	stage.accessibility->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_DEFAULT);
	stage.settle();
	CHECK(icon_of(toasts[0])->get_self_modulate() == Color(1, 0, 1));
}

TEST_CASE("[SceneTree][ToastView] REQ-17: an own look is made once, when its toast appears") {
	Stage stage;
	ToastView *view = stage.add_view(Size2(600, 140)); // Two looks of 50 pixels, one gap and the margins.
	LookScriptInstance *script = memnew(LookScriptInstance);
	view->set_script_instance(script);

	SUBCASE("Not for a toast that waits") {
		Ref<ToastMessage> first = stage.push("A");
		stage.push("B");
		stage.push("C");
		stage.settle();
		stage.settle();
		CHECK(toasts_of(view).size() == 2);
		CHECK(script->made == PackedStringArray({ "A", "B" }));

		stage.server->close_toast(first);
		stage.settle();
		stage.settle();
		CHECK(toasts_of(view).size() == 2);
		CHECK(script->made == PackedStringArray({ "A", "B", "C" }));
	}
	SUBCASE("A look that was too tall is kept until its toast appears") {
		Ref<ToastMessage> first = stage.push("A");
		first->set_priority(ToastMessage::PRIORITY_HIGH);
		stage.settle();
		stage.push("Tall 1")->set_priority(ToastMessage::PRIORITY_LOW);
		stage.settle();
		Ref<ToastMessage> second = stage.push("Tall 2");
		stage.settle();
		CHECK(toasts_of(view).size() == 1);
		CHECK(script->made == PackedStringArray({ "A", "Tall 1", "Tall 2" }));

		stage.server->close_toast(second);
		stage.server->close_toast(first);
		stage.settle();
		CHECK(stage.server->get_waiting_toasts().is_empty());
		CHECK(toasts_of(view).size() == 1);
		CHECK(script->made.size() == 3);
	}
}

TEST_CASE("[SceneTree][ToastView] REQ-16: a low own look shows beside a high one") {
	Stage stage;
	ToastView *view = stage.add_view(Size2(600, 180)); // Looks of 90 and 50 pixels, but not two of 90.
	LookScriptInstance *script = memnew(LookScriptInstance);
	view->set_script_instance(script);

	stage.push("Tall");
	stage.push("A");
	stage.settle();
	CHECK(toasts_of(view).size() == 2);
	CHECK(stage.server->get_waiting_toasts().is_empty());
	CHECK(script->made == PackedStringArray({ "Tall", "A" }));
}

TEST_CASE("[SceneTree][ToastView] REQ-17: an own look that already has a parent gives an error and the usual look") {
	Stage stage;
	ToastView *view = stage.add_view();
	LookScriptInstance *script = memnew(LookScriptInstance);
	view->set_script_instance(script);
	Control *parent = memnew(Control);
	script->look_with_parent = memnew(Control);
	parent->add_child(script->look_with_parent);

	stage.push("Rain tomorrow");
	ErrorDetector detector;
	ERR_PRINT_OFF;
	stage.settle();
	ERR_PRINT_ON;
	CHECK(detector.has_error);
	LocalVector<Control *> toasts = toasts_of(view);
	REQUIRE(toasts.size() == 1);
	LocalVector<Label *> labels = labels_of(toasts[0]);
	REQUIRE(labels.size() == 1);
	CHECK(labels[0]->get_text() == "Rain tomorrow");
	CHECK(script->look_with_parent->get_parent() == parent);
	memdelete(parent);
}

TEST_CASE("[SceneTree][ToastView] REQ-17: the look follows the theme") {
	Stage stage;
	ToastView *view = stage.add_view();
	stage.push("Rain tomorrow");
	stage.push("Game saved");
	stage.settle();
	LocalVector<Control *> toasts = toasts_of(view);
	REQUIRE(toasts.size() == 2);

	view->add_theme_constant_override("max_width", 300);
	view->add_theme_constant_override("margin", 10);
	view->add_theme_constant_override("separation", 20);
	CHECK(rect_of(toasts[0]) == Rect2(290, 10, 300, 40));
	CHECK(toasts[1]->get_position() == Point2(290, 70));

	view->add_theme_constant_override("max_width", 0);
	view->add_theme_constant_override("margin", -5);
	view->add_theme_constant_override("separation", -5);
	CHECK(rect_of(toasts[0]) == Rect2(0, 0, 600, 40));
	CHECK(toasts[1]->get_position() == Point2(0, 40));

	view->add_theme_constant_override("icon_size", 48);
	CHECK(toasts[0]->get_size().y == 64);
	CHECK(icon_of(toasts[0])->get_custom_minimum_size() == Size2(48, 48));
	view->add_theme_constant_override("stripe_width", 0);
	stage.settle();
	CHECK(icon_of(toasts[0])->get_global_position().x == 10);

	view->add_theme_color_override("font_color", Color(1, 0, 0));
	view->add_theme_font_size_override("font_size", 40);
	CHECK(labels_of(toasts[0])[0]->get_theme_color("font_color") == Color(1, 0, 0));
	CHECK(labels_of(toasts[0])[0]->get_theme_font_size("font_size") == 40);

	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_content_margin_all(50);
	view->add_theme_style_override("panel", style);
	CHECK(toasts[0]->get_size().y > 140);
}

TEST_CASE("[SceneTree][ToastView] REQ-21: a new toast is read aloud once, without cutting off other speech") {
	Stage stage;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant before = settings->get_setting("audio/general/text_to_speech");
	settings->set_setting("audio/general/text_to_speech", true);
	DisplayServerMock *display = static_cast<DisplayServerMock *>(DisplayServer::get_singleton());
	display->set_text_to_speech(true);
	TTSServer *tts = TTSServer::get_singleton();
	Ref<TTSPersona> persona;
	persona.instantiate();
	persona->set_persona_name("toast_test");
	persona->set_interrupt(true);
	tts->add_persona(persona);
	stage.accessibility->set_speech_persona("toast_test");
	ToastView *view = stage.add_view();
	view->set_max_visible_count(1);

	// Off by default.
	stage.push("Not read");
	stage.settle();
	CHECK(display->get_spoken_texts().is_empty());
	stage.server->close_all_toasts();
	stage.settle();

	stage.accessibility->set_speak_toasts(true);
	Ref<ToastMessage> toast;
	toast.instantiate();
	toast->set_title("Storage almost full");
	toast->set_text("Only 8 places are free.");
	stage.server->push_toast(toast);
	stage.settle();
	PackedStringArray expected = { "Storage almost full\nOnly 8 places are free." };
	CHECK(display->get_spoken_texts() == expected);

	// Not again: repeated, with a new text, or on another view.
	stage.server->push_toast(toast);
	stage.settle();
	toast->set_text("Only 7 places are free.");
	stage.settle();
	stage.add_view()->set_max_visible_count(1);
	stage.settle();
	CHECK(display->get_spoken_texts() == expected);

	// Nor when it comes back from the queue.
	Ref<ToastMessage> urgent;
	urgent.instantiate();
	urgent->set_text("Connection lost");
	urgent->set_priority(ToastMessage::PRIORITY_HIGH);
	stage.server->push_toast(urgent);
	stage.settle();
	stage.server->close_toast(urgent);
	stage.settle();
	CHECK(stage.server->get_shown_toasts().has(toast));
	expected.push_back("Connection lost");
	CHECK(display->get_spoken_texts() == expected);

	// Sent again after it was closed, it is new.
	stage.server->close_toast(urgent);
	stage.server->close_toast(toast);
	stage.settle();
	stage.server->push_toast(urgent);
	stage.settle();
	expected.push_back("Connection lost");
	CHECK(display->get_spoken_texts() == expected);
	CHECK_FALSE(display->is_speech_interrupted());
	CHECK(persona->is_interrupt());

	// A screen reader reads the toast itself.
	display->set_screen_reader_active(true);
	stage.push("Game saved", ToastMessage::KIND_ERROR);
	stage.server->close_toast(urgent);
	stage.settle();
	CHECK(toasts_of(stage.views[1]).size() == 1);
	CHECK(display->get_spoken_texts() == expected);
	display->set_screen_reader_active(false);

	stage.accessibility->set_speak_toasts(false);
	stage.accessibility->set_speech_persona("");
	tts->remove_persona("toast_test");
	tts->stop();
	display->set_text_to_speech(false);
	settings->set_setting("audio/general/text_to_speech", before);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][ToastView] REQ-18: the editor shows samples and leaves the queue alone") {
	Stage stage;
	const bool before = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
	ToastView *view = stage.add_view();

	LocalVector<Control *> toasts = toasts_of(view);
	CHECK(toasts.size() == 3);
	if (toasts.size() == 3) {
		CHECK(labels_of(toasts[0])[0]->get_text() == "Sample information");
		CHECK(labels_of(toasts[1])[0]->get_text() == "Sample success");
		CHECK(labels_of(toasts[2])[0]->get_text() == "Sample title");
		CHECK(toasts[0]->get_position() == Point2(184, 16));
	}
	CHECK(view->get_child_count(false) == 0);
	CHECK(stage.server->get_shown_toasts().is_empty());

	view->set_max_visible_count(2);
	view->advance_animations(0.1); // The third one fades out.
	toasts = toasts_of(view);
	CHECK(toasts.size() == 3);
	if (toasts.size() == 3) {
		CHECK(toasts[1]->get_modulate().a == 1);
		CHECK(toasts[2]->get_modulate().a == doctest::Approx(0.5));
	}
	view->advance_animations(1.0);
	CHECK(toasts_of(view).size() == 2);
	view->set_size(Size2(600, 60));
	view->advance_animations(1.0);
	CHECK(toasts_of(view).size() == 1);

	stage.views.clear();
	memdelete(view);
	Engine::get_singleton()->set_editor_hint(before);
}
#endif // TOOLS_ENABLED

} // namespace TestToastView

#endif // ADVANCED_GUI_DISABLED
