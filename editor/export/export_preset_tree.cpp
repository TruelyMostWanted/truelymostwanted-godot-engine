/**************************************************************************/
/*  export_preset_tree.cpp                                                */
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

#include "export_preset_tree.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/export/editor_export.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/texture_rect.h"

void ExportPresetTree::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_POSTINITIALIZE: {
			// Not in the constructor: this class has no signals there, and a Tree no font yet.
			set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // The names are user input.
			connect(SceneStringName(item_selected), callable_mp(this, &ExportPresetTree::_item_selected));
		} break;

		case NOTIFICATION_THEME_CHANGED:
		case NOTIFICATION_TRANSLATION_CHANGED: {
			for (int i = 0; i < get_preset_count(); i++) {
				_update_entry(i);
			}
		} break;

		case NOTIFICATION_RESIZED: {
			if (get_selected()) {
				scroll_to_item(get_selected()); // In a small window the chosen preset stays in sight.
			}
		} break;
	}
}

void ExportPresetTree::_bind_methods() {
	ADD_SIGNAL(MethodInfo("preset_selected", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("preset_moved", PropertyInfo(Variant::INT, "from"), PropertyInfo(Variant::INT, "to")));
}

void ExportPresetTree::_update_entry(int p_index) {
	if (!is_inside_tree() || !get_root() || p_index >= EditorExport::get_singleton()->get_export_preset_count()) {
		return;
	}
	TreeItem *item = get_root()->get_child(p_index);
	const Ref<EditorExportPreset> preset = EditorExport::get_singleton()->get_export_preset(p_index);

	item->set_text(COLUMN_NAME, preset->get_name());
	item->set_tooltip_text(COLUMN_NAME, preset->get_name());
	item->set_icon(COLUMN_NAME, preset->get_platform()->get_logo());
	item->set_icon(COLUMN_RUNNABLE, preset->is_runnable() ? get_editor_theme_icon(SNAME("Play")) : Ref<Texture2D>());
	item->set_tooltip_text(COLUMN_RUNNABLE, preset->is_runnable() ? TTR("Runnable: Remote Deploy uses this preset.") : String());

	if (!entries[p_index].checked) {
		return;
	}
	const ExportPresetCheck &check = entries[p_index].check;
	String state;
	String description;
	StringName icon_name;
	Color color;
	switch (check.get_state()) {
		case ExportPresetCheck::STATE_READY: {
			state = TTR("Ready");
			description = TTR("This preset can be exported.");
			icon_name = SNAME("StatusSuccess");
			color = get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor));
		} break;
		case ExportPresetCheck::STATE_NO_PATH: {
			state = TTR("No path");
			description = TTR("This preset has no export path. Export Project asks for it, Export All needs it.");
			icon_name = SNAME("StatusWarning");
			color = get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
		} break;
		case ExportPresetCheck::STATE_PROBLEMS: {
			const int count = check.get_blocking_count();
			state = vformat(TTRN("%d problem", "%d problems", count), count);
			description = check.get_blocking_text();
			icon_name = SNAME("StatusError");
			color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
		} break;
	}
	item->set_text(COLUMN_STATE, state);
	item->set_custom_color(COLUMN_STATE, color);
	item->set_tooltip_text(COLUMN_STATE, description);
	item->set_icon(COLUMN_STATE_ICON, get_editor_theme_icon(icon_name));
	item->set_tooltip_text(COLUMN_STATE_ICON, description);
}

void ExportPresetTree::update_presets() {
	selecting = true;
	clear();
	entries.clear();
	TreeItem *top = create_item();
	for (int i = 0; i < EditorExport::get_singleton()->get_export_preset_count(); i++) {
		TreeItem *item = create_item(top);
		item->set_text_overrun_behavior(COLUMN_NAME, TextServer::OVERRUN_TRIM_ELLIPSIS);
		item->set_text_overrun_behavior(COLUMN_STATE, TextServer::OVERRUN_NO_TRIMMING); // The column gets as wide as its text.
		item->set_icon_max_width(COLUMN_NAME, 24 * EDSCALE);
		entries.push_back(Entry());
		_update_entry(i);
	}
	selecting = false;
}

void ExportPresetTree::check_preset(int p_index) {
	ERR_FAIL_INDEX(p_index, get_preset_count());
	entries[p_index].check = ExportPresetCheck::run(EditorExport::get_singleton()->get_export_preset(p_index));
	entries[p_index].checked = true;
	_update_entry(p_index);
}

void ExportPresetTree::check_all_presets() {
	for (int i = 0; i < get_preset_count(); i++) {
		check_preset(i);
	}
}

const ExportPresetCheck &ExportPresetTree::get_check(int p_index) const {
	static const ExportPresetCheck none;
	ERR_FAIL_INDEX_V(p_index, get_preset_count(), none);
	return entries[p_index].check;
}

bool ExportPresetTree::are_all_presets_ready() const {
	for (const Entry &entry : entries) {
		if (!entry.checked || entry.check.get_state() != ExportPresetCheck::STATE_READY) {
			return false;
		}
	}
	return !entries.is_empty();
}

int ExportPresetTree::get_current() const {
	TreeItem *item = get_selected();
	return item ? item->get_index() : -1;
}

void ExportPresetTree::select_preset(int p_index) {
	selecting = true;
	if (p_index < 0 || p_index >= get_preset_count()) {
		deselect_all();
	} else {
		TreeItem *item = get_root()->get_child(p_index);
		if (get_selected() != item) {
			item->select(COLUMN_NAME);
			scroll_to_item(item);
		}
	}
	selecting = false;
}

void ExportPresetTree::_item_selected() {
	if (!selecting) {
		emit_signal(SNAME("preset_selected"), get_current());
	}
}

Variant ExportPresetTree::get_drag_data_fw(const Point2 &p_point, Control *p_from) {
	TreeItem *item = p_point == Vector2(Math::INF, Math::INF) ? get_selected() : get_item_at_position(p_point);
	if (!item) {
		return Variant();
	}

	HBoxContainer *preview = memnew(HBoxContainer);
	TextureRect *logo = memnew(TextureRect);
	logo->set_texture(item->get_icon(COLUMN_NAME));
	preview->add_child(logo);
	Label *label = memnew(Label);
	label->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	label->set_text(item->get_text(COLUMN_NAME));
	label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Don't translate user input.
	preview->add_child(label);
	set_drag_preview(preview);

	Dictionary drag;
	drag["type"] = "export_preset";
	drag["preset"] = item->get_index();
	return drag;
}

bool ExportPresetTree::can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const {
	const Dictionary drag = p_data;
	if (String(drag.get("type", "")) != "export_preset") {
		return false;
	}
	const_cast<ExportPresetTree *>(this)->set_drop_mode_flags(DROP_MODE_INBETWEEN);
	return true;
}

void ExportPresetTree::drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) {
	const Dictionary drag = p_data;
	const int from = drag["preset"];
	const bool by_keyboard = p_point == Vector2(Math::INF, Math::INF);
	TreeItem *item = by_keyboard ? get_selected() : get_item_at_position(p_point);

	int to = get_preset_count(); // Below the last one.
	if (item) {
		to = item->get_index();
		if (get_drop_section_at_position(by_keyboard ? get_item_rect(item).position : p_point) > 0) {
			to++;
		}
	}
	if (to > from) {
		to--;
	}
	if (to != from) {
		emit_signal(SNAME("preset_moved"), from, to);
	}
}

ExportPresetTree::ExportPresetTree() {
	set_columns(COLUMN_MAX);
	set_hide_root(true);
	set_select_mode(SELECT_ROW);
	set_theme_type_variation("TreeSecondary");
	set_custom_minimum_size(Size2(270, 80) * EDSCALE); // A name of usual length with its state, and two presets.
	add_theme_constant_override("item_margin", 0); // No preset is below another one, the room belongs to the name.
	set_column_clip_content(COLUMN_NAME, true);
	for (int i = COLUMN_RUNNABLE; i < COLUMN_MAX; i++) {
		set_column_expand(i, false);
	}
	SET_DRAG_FORWARDING_GCD(this, ExportPresetTree);
}
