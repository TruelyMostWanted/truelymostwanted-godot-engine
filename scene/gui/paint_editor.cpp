/**************************************************************************/
/*  paint_editor.cpp                                                      */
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

#include "paint_editor.h"

#include "core/input/input_event.h"
#include "core/input/shortcut.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/paint_layer_panel.h"
#include "scene/gui/paint_toolbar.h"
#include "scene/gui/separator.h"
#include "scene/theme/theme_db.h"

void PaintEditor::_update_theme() {
	const int separation = MAX(0, theme_cache.separation);
	main_box->add_theme_constant_override("separation", separation);
	top_box->add_theme_constant_override("separation", separation);
	middle_box->add_theme_constant_override("separation", separation);

	// The two buttons look like the other ones of the toolbar, which hears of a new theme only after this.
	const int side = MAX(0, get_theme_constant(SNAME("button_size"), SNAME("PaintToolbar")));
	undo_button->set_button_icon(theme_cache.undo);
	redo_button->set_button_icon(theme_cache.redo);
	undo_button->set_custom_minimum_size(Size2(side, side));
	redo_button->set_custom_minimum_size(Size2(side, side));
	layer_panel->set_custom_minimum_size(Size2(Math::round(235 * get_theme_default_base_scale()), 0));
}

void PaintEditor::_update_undo_buttons() {
	undo_button->set_disabled(!undo_redo->has_undo());
	redo_button->set_disabled(!undo_redo->has_redo());
}

void PaintEditor::_history_changed() {
	const int history_count = undo_redo->get_history_count();
	if (steps.size() > history_count) {
		steps.resize(history_count); // The game has cleared the history, or its new action has removed what could be redone.
	}
	// An undone step at the place of a done action is gone: an action of the game has taken its place.
	const int done_count = MIN(steps.size(), undo_redo->get_current_action() + 1);
	for (int i = 0; i < done_count; i++) {
		if (steps[i].is_valid() && !steps[i]->is_applied()) {
			steps.write[i].unref();
		}
	}
	// A new action pushes the oldest ones out right after this signal, and their steps have to go with them.
	const int max_steps = undo_redo->get_max_steps();
	if (undo_redo->is_committing_action() && max_steps > 0 && history_count > max_steps) {
		steps = steps.slice(MIN(steps.size(), history_count - max_steps));
	}
	_update_undo_buttons();
}

void PaintEditor::_undo_pressed() {
	if (!canvas->is_painting()) { // The stroke would lie on pixels that are gone.
		undo_redo->undo();
	}
}

void PaintEditor::_redo_pressed() {
	if (!canvas->is_painting()) {
		undo_redo->redo();
	}
}

// A game can also set the picture at the canvas.
void PaintEditor::_canvas_changed() {
	if (canvas->get_picture() != history_picture) {
		_clear_history();
	}
}

void PaintEditor::_step_finished(const Ref<PaintStep> &p_step) {
	if (history_enabled) {
		_add_to_history(p_step);
	}
	emit_signal(SNAME("step_finished"), p_step);
}

void PaintEditor::_add_to_history(const Ref<PaintStep> &p_step) {
	ERR_FAIL_COND_MSG(undo_redo->get_action_level() > 0, "The step cannot be undone, because an action of the game is still open. Call commit_action() first.");

	steps.resize(undo_redo->get_current_action() + 1); // What can be redone goes now, and actions of the game have no step.
	undo_redo->create_action(p_step->get_action_name());
	undo_redo->add_do_method(callable_mp(p_step.ptr(), &PaintStep::apply));
	undo_redo->add_undo_method(callable_mp(p_step.ptr(), &PaintStep::revert));
	undo_redo->commit_action(false); // The change is already done.
	steps.push_back(p_step);
	_limit_history();
}

// Removes the oldest steps until the rest fits into the memory limit.
void PaintEditor::_limit_history() {
	if (undo_redo->get_action_level() > 0) {
		return;
	}
	const int last = undo_redo->get_current_action();
	if (last < 0) {
		return;
	}
	steps.resize(undo_redo->get_history_count());
	int64_t memory = 0;
	for (const Ref<PaintStep> &step : steps) {
		memory += step.is_valid() ? step->get_memory_usage() : 0;
	}
	int removed_count = 0;
	while (memory > undo_memory_limit && removed_count < last) {
		memory -= steps[removed_count].is_valid() ? steps[removed_count]->get_memory_usage() : 0;
		removed_count++;
	}
	if (memory > undo_memory_limit) {
		undo_redo->discard_redo();
	}
	if (removed_count > 0) {
		// `UndoRedo` removes old actions only when a new one comes, so it gets an empty one for a moment.
		const int max_steps = undo_redo->get_max_steps();
		undo_redo->set_max_steps(last + 2 - removed_count);
		undo_redo->create_action();
		undo_redo->commit_action(false); // `_history_changed()` removes the steps.
		undo_redo->set_max_steps(max_steps);
		undo_redo->undo();
		undo_redo->discard_redo();
	}
	steps.resize(undo_redo->get_history_count());
	_update_undo_buttons();
}

void PaintEditor::_clear_history() {
	history_picture = canvas->get_picture();
	steps.clear();
	undo_redo->clear_history();
}

void PaintEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		_update_theme();
	}
}

void PaintEditor::set_history_enabled(bool p_enabled) {
	if (history_enabled == p_enabled) {
		return;
	}
	history_enabled = p_enabled;
	_clear_history();
	undo_button->set_visible(history_enabled);
	redo_button->set_visible(history_enabled);
	undo_separator->set_visible(history_enabled);
}

void PaintEditor::set_layers_visible(bool p_visible) {
	layers_visible = p_visible;
	layer_panel->set_visible(p_visible);
}

void PaintEditor::set_picture(const Ref<PaintPicture> &p_picture) {
	canvas->set_picture(p_picture);
	_clear_history();
}

Ref<PaintPicture> PaintEditor::get_picture() const {
	return canvas->get_picture();
}

void PaintEditor::set_undo_memory_limit(int64_t p_bytes) {
	ERR_FAIL_COND_MSG(p_bytes < 0, vformat("The memory limit of the undo cannot be negative, but it is %d.", p_bytes));
	undo_memory_limit = p_bytes;
	_limit_history();
}

void PaintEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_history_enabled", "value"), &PaintEditor::set_history_enabled);
	ClassDB::bind_method(D_METHOD("is_history_enabled"), &PaintEditor::is_history_enabled);
	ClassDB::bind_method(D_METHOD("set_layers_visible", "value"), &PaintEditor::set_layers_visible);
	ClassDB::bind_method(D_METHOD("are_layers_visible"), &PaintEditor::are_layers_visible);
	ClassDB::bind_method(D_METHOD("set_picture", "value"), &PaintEditor::set_picture);
	ClassDB::bind_method(D_METHOD("get_picture"), &PaintEditor::get_picture);
	ClassDB::bind_method(D_METHOD("set_undo_memory_limit", "value"), &PaintEditor::set_undo_memory_limit);
	ClassDB::bind_method(D_METHOD("get_undo_memory_limit"), &PaintEditor::get_undo_memory_limit);
	ClassDB::bind_method(D_METHOD("get_paint_canvas"), &PaintEditor::get_paint_canvas);
	ClassDB::bind_method(D_METHOD("get_undo_redo"), &PaintEditor::get_undo_redo);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "picture", PROPERTY_HINT_RESOURCE_TYPE, PaintPicture::get_class_static()), "set_picture", "get_picture");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "layers_visible"), "set_layers_visible", "are_layers_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "history_enabled"), "set_history_enabled", "is_history_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "undo_memory_limit", PROPERTY_HINT_NONE, "suffix:B"), "set_undo_memory_limit", "get_undo_memory_limit");

	ADD_SIGNAL(MethodInfo("step_finished", PropertyInfo(Variant::OBJECT, "step", PROPERTY_HINT_RESOURCE_TYPE, PaintStep::get_class_static())));

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, PaintEditor, separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintEditor, undo);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintEditor, redo);
}

PaintEditor::PaintEditor() {
	undo_redo = memnew(UndoRedo);
	undo_redo->connect(SNAME("version_changed"), callable_mp(this, &PaintEditor::_history_changed));

	main_box = memnew(VBoxContainer);
	add_child(main_box, false, INTERNAL_MODE_FRONT);
	top_box = memnew(HBoxContainer);
	main_box->add_child(top_box);
	middle_box = memnew(HBoxContainer);
	middle_box->set_v_size_flags(SIZE_EXPAND_FILL);
	main_box->add_child(middle_box);

	const String names[] = { ETR("Undo"), ETR("Redo") };
	const char *actions[] = { "ui_undo", "ui_redo" };
	Button **buttons[] = { &undo_button, &redo_button };
	for (int i = 0; i < 2; i++) {
		Ref<InputEventAction> event;
		event.instantiate();
		event->set_action(actions[i]);
		Ref<Shortcut> shortcut;
		shortcut.instantiate();
		shortcut->set_name(names[i]);
		shortcut->set_events({ event });

		Button *button = memnew(Button);
		button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		button->set_v_size_flags(SIZE_SHRINK_BEGIN); // The toolbar can wrap into several rows.
		button->set_tooltip_text(names[i]);
		button->set_accessibility_name(names[i]);
		button->set_shortcut(shortcut);
		button->set_shortcut_context(this); // Another part of the game may have its own undo.
		top_box->add_child(button);
		*buttons[i] = button;
	}
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &PaintEditor::_undo_pressed));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &PaintEditor::_redo_pressed));

	undo_separator = memnew(VSeparator);
	top_box->add_child(undo_separator);

	toolbar = memnew(PaintToolbar);
	toolbar->set_h_size_flags(SIZE_EXPAND_FILL);
	top_box->add_child(toolbar);

	canvas = memnew(PaintCanvas);
	canvas->set_h_size_flags(SIZE_EXPAND_FILL);
	middle_box->add_child(canvas);

	layer_panel = memnew(PaintLayerPanel);
	middle_box->add_child(layer_panel);

	toolbar->set_canvas(canvas);
	layer_panel->set_canvas(canvas);
	canvas->connect(SNAME("settings_changed"), callable_mp(this, &PaintEditor::_canvas_changed));
	canvas->connect(SNAME("step_finished"), callable_mp(this, &PaintEditor::_step_finished));
	layer_panel->connect(SNAME("step_finished"), callable_mp(this, &PaintEditor::_step_finished));
	_update_undo_buttons();
}

PaintEditor::~PaintEditor() {
	undo_redo->disconnect(SNAME("version_changed"), callable_mp(this, &PaintEditor::_history_changed)); // The buttons are already gone.
	memdelete(undo_redo);
}
