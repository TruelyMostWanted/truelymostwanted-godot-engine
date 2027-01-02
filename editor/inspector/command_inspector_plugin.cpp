/**************************************************************************/
/*  command_inspector_plugin.cpp                                          */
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

#include "command_inspector_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/second_property_name.h"
#include "editor/doc/editor_help.h"
#include "editor/editor_string_names.h"
#include "editor/inspector/editor_properties_array_dict.h"
#include "editor/inspector/editor_property_name_processor.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/scene_string_names.h"

String EditorPropertyCommand::get_row_name(const Ref<Resource> &p_command) {
	return p_command.is_valid() ? String(p_command->get(SNAME("command_name"))) : String();
}

void EditorPropertyCommand::show_name(Label *p_label, const String &p_name) {
	p_label->set_visible(!p_name.is_empty());
	p_label->set_text(p_name);
	p_label->set_tooltip_text(p_name);
	const float width = p_label->get_theme_font(SceneStringName(font))->get_string_size(p_name, HORIZONTAL_ALIGNMENT_LEFT, -1, p_label->get_theme_font_size(SceneStringName(font_size))).x;
	const float margins = p_label->get_theme_stylebox(CoreStringName(normal))->get_minimum_size().x; // The Modern theme has some.
	p_label->set_custom_minimum_size(Size2(MIN(Math::ceil(width), 120 * EDSCALE) + margins, 0));
}

void EditorPropertyCommand::_update_name() {
	show_name(name_label, get_row_name(shown_command));
}

void EditorPropertyCommand::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		name_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor)));
		_update_name();
	}
}

void EditorPropertyCommand::update_property() {
	EditorPropertyResource::update_property();

	const Ref<Resource> command = get_edited_property_value();
	if (command != shown_command) {
		const Callable update_name = callable_mp(this, &EditorPropertyCommand::_update_name);
		if (shown_command.is_valid()) {
			shown_command->disconnect_changed(update_name);
		}
		shown_command = command;
		if (shown_command.is_valid()) {
			shown_command->connect_changed(update_name); // The name can change in the fields below the row.
		}
	}
	_update_name();
}

EditorPropertyCommand::EditorPropertyCommand() {
	name_label = memnew(Label);
	name_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	name_label->set_theme_type_variation("LabelNoMargin");
	name_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	name_label->set_mouse_filter(MOUSE_FILTER_PASS); // For the tooltip with the whole name.
	add_inline_control(name_label, INLINE_CONTROL_RIGHT);
}

///////////////////////////////////////////////////////////////////////////////

String EditorInspectorPluginCommand::get_constant_text(const StringName &p_class, const StringName &p_enum, int p_value) {
	const DocData::ClassDoc *class_doc = EditorHelp::get_doc(p_class);
	if (class_doc == nullptr) {
		return String();
	}
	for (const DocData::ConstantDoc &constant : class_doc->constants) {
		if (constant.enumeration == p_enum && constant.value.to_int() == p_value) {
			return get_readable_text(p_class, p_enum, DTR(constant.description).strip_edges().get_slicec('\n', 0));
		}
	}
	return String();
}

String EditorInspectorPluginCommand::get_property_label(const StringName &p_class, const String &p_property) {
	const EditorPropertyNameProcessor *processor = EditorPropertyNameProcessor::get_singleton();
	const String shown = SecondPropertyName::get_shown(p_class, p_property);
	return processor ? processor->process_name(shown, EditorPropertyNameProcessor::get_default_inspector_style(), shown, p_class) : shown.capitalize();
}

String EditorInspectorPluginCommand::get_readable_text(const StringName &p_class, const StringName &p_enum, const String &p_bbcode) {
	const int LONGEST_SEE = 24; // The word before the method, in every language.
	const String enum_prefix = String(p_enum).to_snake_case().to_upper() + "_";
	String text;
	int pos = 0;
	while (pos < p_bbcode.length()) {
		const int tag_start = p_bbcode.find_char('[', pos);
		const int tag_end = tag_start < 0 ? -1 : p_bbcode.find_char(']', tag_start);
		if (tag_end < 0) {
			text += p_bbcode.substr(pos);
			break;
		}
		text += p_bbcode.substr(pos, tag_start - pos);
		pos = tag_end + 1;

		const String tag = p_bbcode.substr(tag_start + 1, tag_end - tag_start - 1);
		const String kind = tag.get_slicec(' ', 0);
		const String target = tag.get_slicec(' ', 1);
		if (target.is_empty()) {
			if (!tag.is_empty() && is_ascii_upper_case(tag[0])) {
				text += tag; // A class.
			}
			continue; // Else a style, such as [code].
		}
		if ((kind == "method" || kind == "member") && target.contains_char('.') && pos < p_bbcode.length() && p_bbcode[pos] == '.') {
			// A sentence that only names the call helps nobody in a tooltip.
			const int sentence_start = text.rfind(". ") + 1; // 0 for the first sentence.
			if (text.length() - sentence_start <= LONGEST_SEE && (sentence_start > 0 || text.is_empty())) {
				text = text.left(sentence_start);
				pos++;
				continue;
			}
		}
		if (kind == "member") {
			text += get_property_label(p_class, target.get_slicec('.', target.get_slice_count(".") - 1));
		} else if (kind == "constant" && target.begins_with(enum_prefix)) {
			text += target.trim_prefix(enum_prefix).capitalize();
		} else if (kind == "method") {
			text += target + "()";
		} else {
			text += target;
		}
	}
	return text.strip_edges();
}

void EditorInspectorPluginCommand::add_command_editor(const String &p_path, const String &p_hint_text, String (*p_get_tooltip)(int p_value)) {
	EditorPropertyEnum *editor = memnew(EditorPropertyEnum);
	editor->setup(p_hint_text.split(","));
	OptionButton *options = editor->get_option_button();
	for (int i = 0; i < options->get_item_count(); i++) {
		options->set_item_tooltip(i, p_get_tooltip(options->get_item_metadata(i)));
	}
	add_property_editor(p_path, editor);
}

bool EditorInspectorPluginCommand::is_list(Object *p_object) {
	return Object::cast_to<EditorPropertyArray>(p_object) != nullptr;
}

bool EditorInspectorPluginCommand::add_row_editor(Object *p_object, Variant::Type p_type, const String &p_path, PropertyHint p_hint, const String &p_hint_text, const StringName &p_class) {
	if (p_type != Variant::OBJECT || p_hint != PROPERTY_HINT_RESOURCE_TYPE || p_hint_text != p_class) {
		return false;
	}
	EditorPropertyCommand *row = memnew(EditorPropertyCommand);
	row->setup(p_object, p_path, p_hint_text);
	const PackedStringArray open_in_new_inspector = EDITOR_GET("interface/inspector/resources_to_open_in_new_inspector");
	for (const String &type : open_in_new_inspector) {
		if (ClassDB::is_parent_class(p_class, type)) {
			row->set_use_sub_inspector(false); // As the row of any other resource.
		}
	}
	add_property_editor(p_path, row);
	return true;
}
