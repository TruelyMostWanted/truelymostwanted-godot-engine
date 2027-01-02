/**************************************************************************/
/*  export_section_page.cpp                                               */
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

#include "export_section_page.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/export/editor_export_platform.h"
#include "editor/export/export_section.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_button.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"

void ExportSectionPage::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			options_filter->set_right_icon(get_editor_theme_icon(SNAME("Search")));
		} break;
	}
}

void ExportSectionPage::_bind_methods() {
	ADD_SIGNAL(MethodInfo("option_edited", PropertyInfo(Variant::STRING_NAME, "option")));
}

Control *ExportSectionPage::get_filter_bar() const {
	return filter_bar;
}

ExportSection *ExportSectionPage::add_section(const StringName &p_id, const String &p_title) {
	ExportSection *section = memnew(ExportSection(p_id, p_title));
	section->set_folded(!open_sections.has(p_id));
	section->connect("folding_changed", callable_mp(this, &ExportSectionPage::_section_folded).bind(section));
	sections.push_back(section);
	add_child(section);
	return section;
}

void ExportSectionPage::_section_folded(bool p_folded, ExportSection *p_section) {
	if (folding || _is_filtering()) {
		return; // A search opens sections only as long as it lasts.
	}
	const String id = p_section->get_id();
	open_sections.erase(id);
	if (!p_folded) {
		open_sections.push_back(id);
	}
	EditorSettings::get_singleton()->set_project_metadata("export_window", "open_sections", open_sections);
}

bool ExportSectionPage::_is_filtering() const {
	return !options_filter->get_text().is_empty() || not_default->is_pressed();
}

void ExportSectionPage::_update_preset_flags() {
	if (_is_filtering()) {
		// A hidden Inspector does not build its list, and `apply_filter()` counts what is in it.
		platform_section->show();
		platform_section->set_folded(false);
		platform_section->get_content()->show(); // The section itself does it later, when it sorts its children.
	}
	const bool searching = !options_filter->get_text().is_empty();
	advanced_options->set_disabled(searching);
	advanced_options->set_pressed_no_signal(searching || bool(EDITOR_GET("_export_preset_advanced_mode")));
	advanced_options->set_tooltip_text(searching ? TTRC("Advanced settings are always shown when searching.") : TTRC("If checked, the advanced options will be shown."));
	// Everything a search finds and everything that is not the default is shown unfolded.
	parameters->set_use_folding(!_is_filtering(), false);
	if (preset.is_valid()) {
		preset->set_options_search_active(_is_filtering());
		preset->set_only_not_default_options(not_default->is_pressed());
	}
}

void ExportSectionPage::_filter_changed() {
	_update_preset_flags(); // The Inspector listens to the same field, and `apply_filter()` follows it.
}

void ExportSectionPage::_leave_field() {
	// A field writes its text when it loses the focus. That has to happen before the Inspector removes it, not meanwhile.
	Control *focused = is_inside_tree() ? get_viewport()->gui_get_focus_owner() : nullptr;
	if (focused && parameters->is_ancestor_of(focused)) {
		leaving_field = true;
		focused->release_focus();
		leaving_field = false;
	}
}

void ExportSectionPage::_rebuild_options() {
	_leave_field();
	_update_preset_flags();
	parameters->update_tree();
	apply_filter();
}

void ExportSectionPage::_not_default_pressed() {
	_rebuild_options();
}

void ExportSectionPage::_advanced_options_pressed() {
	EditorSettings::get_singleton()->set_setting("_export_preset_advanced_mode", advanced_options->is_pressed());
	EditorSettings::get_singleton()->save();
	_rebuild_options();
}

int ExportSectionPage::_count_options(const Node *p_node) {
	int count = 0;
	for (int i = 0; i < p_node->get_child_count(); i++) {
		const Node *child = p_node->get_child(i);
		count += Object::cast_to<EditorProperty>(child) ? 1 : _count_options(child);
	}
	return count;
}

EditorProperty *ExportSectionPage::_find_option(Node *p_node, const StringName &p_option) {
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node *child = p_node->get_child(i);
		EditorProperty *property = Object::cast_to<EditorProperty>(child);
		if (!property) {
			property = _find_option(child, p_option);
			if (property) {
				return property;
			}
		} else if (property->get_edited_property() == p_option) {
			return property;
		}
	}
	return nullptr;
}

void ExportSectionPage::apply_filter() {
	const String words = options_filter->get_text();
	const bool filtering = _is_filtering();
	int total = 0;

	folding = true;
	for (ExportSection *section : sections) {
		int count = section->filter_options(words, not_default->is_pressed());
		if (section == platform_section && filtering) {
			count = _count_options(parameters);
		}
		total += count;
		section->set_visible(!filtering || count > 0);
		if (filtering) {
			section->show_found(count);
		}
		section->set_folded(!filtering && !open_sections.has(section->get_id()));
	}
	folding = false;

	nothing_found->set_visible(filtering && total == 0);
	if (words.is_empty()) {
		nothing_found_label->set_text(TTR("All options have their default value."));
		show_all_button->set_text(TTR("Show All Options"));
	} else {
		nothing_found_label->set_text(vformat(TTR("No option matches \"%s\"."), words));
		show_all_button->set_text(TTR("Clear Search"));
	}
	update_summary();
}

void ExportSectionPage::update_summary() {
	if (preset.is_null()) {
		return;
	}
	const Vector<StringName> changed = preset->get_not_default_options();
	platform_section->set_summary(changed.is_empty() ? String() : vformat(TTRN("%d not default", "%d not default", changed.size()), changed.size()));

	// The help text of an option names its default, so that the arrow beside it says what it does.
	const StringName platform_class = preset->get_platform()->get_class_name();
	for (const KeyValue<StringName, PropertyInfo> &E : preset->get_properties()) {
		String description;
		if (changed.has(E.key)) {
			const Variant value = preset->property_get_revert(E.key);
			String value_text = value.is_string() ? "\"" + String(value) + "\"" : value.stringify();
			if (value_text.length() > 80) {
				value_text = value_text.left(80) + "...";
			}
			description = vformat(TTR("Back to the default: %s"), value_text.replace("[", "[lb]"));
		}
		parameters->add_custom_property_description(platform_class, E.key, description);
	}
}

void ExportSectionPage::_option_edited(const String &p_option) {
	if (leaving_field) {
		return; // Whoever removes the field shows everything again.
	}
	emit_signal(SNAME("option_edited"), p_option);
	if (!not_default->is_pressed() || preset.is_null() || !preset->is_option_default(p_option)) {
		return;
	}
	// It has its default again and leaves the list, but never a field somebody types in.
	const Control *focused = get_viewport()->gui_get_focus_owner();
	if (!Object::cast_to<LineEdit>(focused) && !Object::cast_to<TextEdit>(focused)) {
		callable_mp(this, &ExportSectionPage::_rebuild_options).call_deferred();
	}
}

void ExportSectionPage::edit(const Ref<EditorExportPreset> &p_preset) {
	if (preset.is_valid() && preset != p_preset) {
		_leave_field();
		preset->set_options_search_active(false);
		preset->set_only_not_default_options(false);
	}
	preset = p_preset;
	_update_preset_flags();
	if (preset.is_null()) {
		parameters->edit(nullptr);
		return;
	}
	if (parameters->get_edited_object() != preset.ptr()) {
		preset->update_value_overrides();
	}
	platform_logo->set_texture(preset->get_platform()->get_logo());
	parameters->set_object_class(preset->get_platform()->get_class_name());
	parameters->edit(preset.ptr());
}

void ExportSectionPage::clear_options() {
	_leave_field();
	parameters->edit(nullptr);
}

void ExportSectionPage::show_all() {
	options_filter->set_text(String());
	not_default->set_pressed_no_signal(false);
	_rebuild_options();
}

void ExportSectionPage::show_option(const StringName &p_option) {
	ERR_FAIL_COND(preset.is_null());
	if (_is_filtering()) {
		show_all();
	}
	if (!advanced_options->is_pressed()) {
		List<PropertyInfo> shown;
		preset->get_property_list(&shown);
		bool is_shown = false;
		for (const PropertyInfo &property : shown) {
			is_shown = is_shown || property.name == p_option;
		}
		if (!is_shown) {
			advanced_options->set_pressed_no_signal(true);
			_advanced_options_pressed();
		}
	}
	if (platform_section->is_folded()) {
		platform_section->expand();
	}
	_show_option_step(p_option, 3); // The Inspector can build its list again until then.
}

void ExportSectionPage::_show_option_step(const StringName &p_option, int p_frames) {
	if (!is_inside_tree()) {
		return;
	}
	EditorProperty *property = _find_option(parameters, p_option);
	if (property) {
		for (Node *parent = property->get_parent(); parent && parent != parameters; parent = parent->get_parent()) {
			EditorInspectorSection *group = Object::cast_to<EditorInspectorSection>(parent);
			if (group) {
				group->unfold();
			}
		}
	}
	if (p_frames > 0) {
		get_tree()->connect(SNAME("process_frame"), callable_mp(this, &ExportSectionPage::_show_option_step).bind(p_option, p_frames - 1), CONNECT_ONE_SHOT);
		return;
	}
	ERR_FAIL_NULL_MSG(property, vformat("The export option \"%s\" is hidden.", p_option));
	property->select();
	Control *field = property->find_next_valid_focus(); // `EditorProperty::grab_focus()` also takes a hidden button.
	if (field && property->is_ancestor_of(field)) {
		field->grab_focus();
	}
	if (scroll_area) {
		scroll_area->ensure_control_visible(property);
	}
}

void ExportSectionPage::focus_filter() {
	options_filter->grab_focus();
	options_filter->select_all();
}

ExportSectionPage::ExportSectionPage() {
	set_h_size_flags(SIZE_EXPAND_FILL);
	open_sections = EditorSettings::get_singleton()->get_project_metadata("export_window", "open_sections", PackedStringArray({ "options" }));

	filter_bar = memnew(HFlowContainer);
	filter_bar->set_alignment(FlowContainer::ALIGNMENT_END);

	options_filter = memnew(LineEdit);
	options_filter->set_placeholder(TTRC("Filter Options"));
	options_filter->set_accessibility_name(TTRC("Filter Options"));
	options_filter->set_clear_button_enabled(true);
	options_filter->set_virtual_keyboard_show_on_focus(false);
	options_filter->set_h_size_flags(SIZE_EXPAND_FILL);
	options_filter->set_custom_minimum_size(Size2(220 * EDSCALE, 0)); // The switches go into a second line before it gets too small.
	filter_bar->add_child(options_filter);

	not_default = memnew(CheckButton);
	not_default->set_text(TTRC("Not Default"));
	not_default->set_tooltip_text(TTRC("Shows only options that differ from the default of this version of the engine."));
	not_default->connect(SceneStringName(pressed), callable_mp(this, &ExportSectionPage::_not_default_pressed));
	filter_bar->add_child(not_default);

	advanced_options = memnew(CheckButton);
	advanced_options->set_text(TTRC("Advanced Options"));
	advanced_options->connect(SceneStringName(pressed), callable_mp(this, &ExportSectionPage::_advanced_options_pressed));
	filter_bar->add_child(advanced_options);

	platform_section = add_section("options", TTRC("Options"));
	platform_logo = memnew(TextureRect);
	platform_logo->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	platform_logo->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	platform_logo->set_custom_minimum_size(Size2(20, 20) * EDSCALE);
	platform_logo->set_mouse_filter(MOUSE_FILTER_IGNORE);
	platform_section->add_title_bar_control(platform_logo);

	parameters = memnew(EditorInspector);
	parameters->set_vertical_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED); // The whole page scrolls.
	parameters->set_mark_unsaved(false);
	parameters->set_use_doc_hints(true);
	parameters->set_use_folding(true, false);
	parameters->set_use_filter(true);
	platform_section->get_content()->add_child(parameters);
	parameters->connect("property_edited", callable_mp(this, &ExportSectionPage::_option_edited));

	// The order matters: the preset first, then the Inspector, then what it found.
	options_filter->connect(SceneStringName(text_changed), callable_mp(this, &ExportSectionPage::_filter_changed).unbind(1));
	parameters->register_text_enter(options_filter);
	options_filter->connect(SceneStringName(text_changed), callable_mp(this, &ExportSectionPage::apply_filter).unbind(1));

	nothing_found = memnew(VBoxContainer);
	nothing_found->set_alignment(ALIGNMENT_CENTER);
	nothing_found->set_custom_minimum_size(Size2(0, 120 * EDSCALE));
	nothing_found->hide();
	add_child(nothing_found);

	nothing_found_label = memnew(Label);
	nothing_found_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // It holds user input.
	nothing_found_label->set_focus_mode(FOCUS_ACCESSIBILITY);
	nothing_found_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	nothing_found_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	nothing_found->add_child(nothing_found_label);

	show_all_button = memnew(Button);
	show_all_button->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	show_all_button->set_h_size_flags(SIZE_SHRINK_CENTER);
	show_all_button->connect(SceneStringName(pressed), callable_mp(this, &ExportSectionPage::show_all));
	nothing_found->add_child(show_all_button);

	_update_preset_flags();
}
