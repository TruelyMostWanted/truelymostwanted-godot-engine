/**************************************************************************/
/*  responsive_container_editor_plugin.cpp                                */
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

#include "responsive_container_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/style_box_flat.h"

static constexpr int MAX_BOXES = 12; // More would only be a pattern, and the inspector could not get narrow any more.
static constexpr int BOX_GAP = 3;
static constexpr int FRAME_MARGIN = 4;

static String ratio_text(float p_ratio) {
	const String text = String::num(p_ratio, 2);
	return text.contains_char('.') ? text : text + ".0";
}

static Ref<StyleBoxFlat> make_style(const Color &p_color, int p_margin_h, int p_margin_v, int p_corner_radius, const Color &p_border = Color(0, 0, 0, 0)) {
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(p_color);
	style->set_content_margin_individual(p_margin_h * EDSCALE, p_margin_v * EDSCALE, p_margin_h * EDSCALE, p_margin_v * EDSCALE);
	style->set_corner_radius_all(p_corner_radius * EDSCALE);
	style->set_border_width_all(Math::round(EDSCALE));
	style->set_border_color(p_border);
	return style;
}

ResponsiveContainer *ResponsiveLayoutsPreview::_get_container() const {
	return ObjectDB::get_instance<ResponsiveContainer>(container_id);
}

Vector<ResponsiveLayoutsPreview::Box> ResponsiveLayoutsPreview::_get_boxes(const ResponsiveContainer *p_container) const {
	Vector<Box> boxes;
	int more = 0;
	for (int i = 0; i < p_container->get_child_count(); i++) {
		const Control *child = Object::cast_to<Control>(p_container->get_child(i));
		if (!child || child->is_set_as_top_level() || !child->is_visible()) {
			continue;
		}
		if (boxes.size() == MAX_BOXES) {
			more++;
			continue;
		}
		Box box;
		box.name = child->get_name();
		box.width = int(child->get_bound_minimum_size().width);
		boxes.push_back(box);
	}
	if (more > 0) {
		Box box;
		box.name = vformat("+%d", more);
		boxes.push_back(box);
	}
	return boxes;
}

Label *ResponsiveLayoutsPreview::_add_label(Node *p_parent, const String &p_text, const Color &p_color, int p_font_size) const {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	label->set_clip_text(true); // A long name never keeps the inspector wide.
	label->add_theme_color_override(SceneStringName(font_color), p_color);
	label->add_theme_font_size_override(SceneStringName(font_size), p_font_size);
	p_parent->add_child(label);
	return label;
}

// The boxes are placed by a FlexContainer with the values of the rule, so the picture cannot differ from the real layout.
Control *ResponsiveLayoutsPreview::_make_picture(const ResponsiveContainer *p_container, const Ref<ResponsiveRule> &p_rule, const Vector<Box> &p_boxes) const {
	const Color accent = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const Color mono = get_theme_color(SNAME("mono_color"), EditorStringName(Editor));
	const Color font_color = get_theme_color(SceneStringName(font_color), EditorStringName(Editor));
	const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts)) - 3 * EDSCALE;

	const FlexContainer::DirectionMode direction = p_rule.is_valid() ? p_rule->get_direction() : p_container->get_direction();
	const FlexContainer::WrapMode wrap = p_rule.is_valid() ? p_rule->get_wrap() : p_container->get_wrap();
	const FlexContainer::AlignMode align_items = p_rule.is_valid() ? p_rule->get_align_items() : p_container->get_align_items();
	const bool row = direction == FlexContainer::DIRECTION_ROW || direction == FlexContainer::DIRECTION_ROW_REVERSE;
	const bool lines = row && wrap != FlexContainer::WRAP_NONE;

	// Gives the frame the width of its content, but not more than there is.
	FlexContainer *place = memnew(FlexContainer);
	place->set_mouse_filter(MOUSE_FILTER_IGNORE);
	place->set_layout_direction(p_container->is_layout_rtl() ? LAYOUT_DIRECTION_RTL : LAYOUT_DIRECTION_LTR);

	PanelContainer *frame = memnew(PanelContainer);
	frame->set_mouse_filter(MOUSE_FILTER_IGNORE);
	frame->set_custom_minimum_size(Size2(0, 36 * EDSCALE));
	frame->add_theme_style_override(SceneStringName(panel), make_style(Color(0, 0, 0, 0), FRAME_MARGIN, FRAME_MARGIN, 0, Color(mono, 0.25)));
	place->add_child(frame);

	FlexContainer *boxes = memnew(FlexContainer);
	boxes->set_mouse_filter(MOUSE_FILTER_IGNORE);
	boxes->set_direction(direction);
	boxes->set_wrap(lines ? wrap : FlexContainer::WRAP_NONE);
	boxes->set_align_items(row ? align_items : FlexContainer::ALIGN_STRETCH);
	boxes->set_gap(BOX_GAP * EDSCALE);
	boxes->set_line_gap(BOX_GAP * EDSCALE);
	frame->add_child(boxes);

	const Ref<StyleBoxFlat> style = make_style(Color(accent, 0.33), 4, 1, 2, accent);
	int sum = 0;
	int widest = 0;
	for (const Box &box : p_boxes) {
		Label *label = _add_label(boxes, box.name, font_color, font_size);
		label->add_theme_style_override(CoreStringName(normal), style);
		label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		label->set_vertical_alignment(VERTICAL_ALIGNMENT_TOP);
		const int text_width = Math::ceil(font->get_string_size(box.name, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width) + 12 * EDSCALE;
		const int width = MAX(text_width, int(MIN(box.width, 160) * EDSCALE));
		if (row) {
			label->set_flex_basis(width);
			label->set_h_size_flags(SIZE_EXPAND_FILL);
		}
		sum += width;
		widest = MAX(widest, width);
	}

	const int count = p_boxes.size();
	const int per_line = lines ? (count + 1) / 2 : count; // Line breaks are shown with two lines.
	int width = widest;
	if (row) {
		width = (lines ? widest * per_line : sum) + MAX(per_line - 1, 0) * int(BOX_GAP * EDSCALE);
	}
	frame->set_flex_basis(width + 2 * FRAME_MARGIN * EDSCALE);
	return place;
}

void ResponsiveLayoutsPreview::_add_card(const ResponsiveContainer *p_container, const Ref<ResponsiveRule> &p_rule, const String &p_name, const String &p_limits, const Vector<Box> &p_boxes) {
	const Color font_color = get_theme_color(SceneStringName(font_color), EditorStringName(Editor));
	const Color readonly_color = get_theme_color(SNAME("font_readonly_color"), EditorStringName(Editor));
	const int font_size = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));

	Card card;
	card.rule = p_rule;
	card.panel = memnew(PanelContainer);
	card.panel->set_mouse_filter(MOUSE_FILTER_IGNORE);
	list->add_child(card.panel);

	VBoxContainer *content = memnew(VBoxContainer);
	content->set_mouse_filter(MOUSE_FILTER_IGNORE);
	content->add_theme_constant_override("separation", 0);
	card.panel->add_child(content);

	HBoxContainer *head = memnew(HBoxContainer);
	head->set_mouse_filter(MOUSE_FILTER_IGNORE);
	content->add_child(head);
	Label *name_label = _add_label(head, p_name, font_color, font_size);
	name_label->set_h_size_flags(SIZE_EXPAND_FILL);
	name_label->add_theme_font_override(SceneStringName(font), get_theme_font(SNAME("bold"), EditorStringName(EditorFonts)));
	card.used = _add_label(head, TTR("used now"), get_theme_color(SNAME("accent_color"), EditorStringName(Editor)), font_size);
	card.used->set_clip_text(false);
	card.used->set_text_overrun_behavior(TextServer::OVERRUN_NO_TRIMMING);

	_add_label(content, p_limits, readonly_color, font_size - 2 * EDSCALE);
	_add_label(content, vformat(TTR("content needs %d px"), p_container->get_content_width(p_rule)), readonly_color, font_size - 2 * EDSCALE);

	if (!p_boxes.is_empty()) {
		Control *space = memnew(Control);
		space->set_mouse_filter(MOUSE_FILTER_IGNORE);
		space->set_custom_minimum_size(Size2(0, 6 * EDSCALE));
		content->add_child(space);
		content->add_child(_make_picture(p_container, p_rule, p_boxes));
	}
	cards.push_back(card);
}

String ResponsiveLayoutsPreview::describe_limits(const Ref<ResponsiveRule> &p_rule) {
	PackedStringArray limits;
	if (p_rule->get_min_width() > 0) {
		limits.push_back(vformat(TTR("width from %d px"), p_rule->get_min_width()));
	}
	if (p_rule->get_min_aspect_ratio() > 0) {
		limits.push_back(vformat(TTR("ratio from %s"), ratio_text(p_rule->get_min_aspect_ratio())));
	}
	return limits.is_empty() ? TTR("no limit") : String(", ").join(limits);
}

// The pictures take the width there is. Their wish for more would reach the dock: it grows to it, and a TabContainer does not put it back.
Size2 ResponsiveLayoutsPreview::get_desired_size() const {
	return Size2();
}

void ResponsiveLayoutsPreview::_queue_update() {
	if (update_queued || !is_inside_tree()) {
		return;
	}
	update_queued = true;
	callable_mp(this, &ResponsiveLayoutsPreview::_update).call_deferred();
}

void ResponsiveLayoutsPreview::_update() {
	update_queued = false;
	const ResponsiveContainer *container = _get_container();
	if (!container || !is_inside_tree()) {
		return;
	}

	const TypedArray<ResponsiveRule> rules = container->get_rules();
	const Vector<Box> boxes = _get_boxes(container);

	// Dragging the width of the container comes here on every step, so the cards are only built again if something else changed.
	Array wanted = { container->is_layout_rtl(), container->get_direction(), container->get_wrap(), container->get_align_items(), container->get_content_width(Ref<ResponsiveRule>()) };
	for (const Box &box : boxes) {
		wanted.push_back(box.name);
		wanted.push_back(box.width);
	}
	for (int i = 0; i < rules.size(); i++) {
		const Ref<ResponsiveRule> rule = rules[i];
		wanted.push_back(rule);
		if (rule.is_valid()) {
			wanted.append_array({ rule->get_name(), describe_limits(rule), rule->get_direction(), rule->get_wrap(), rule->get_align_items(), container->get_content_width(rule) });
		}
	}

	if (wanted != shown) {
		shown = wanted;
		cards.clear();
		while (list->get_child_count() > 0) {
			Node *child = list->get_child(0);
			list->remove_child(child);
			child->queue_free();
		}
		for (int i = 0; i < rules.size(); i++) {
			const Ref<ResponsiveRule> rule = rules[i];
			if (rule.is_valid()) {
				_add_card(container, rule, rule->get_name().is_empty() ? vformat(TTR("Rule %d"), i) : rule->get_name(), describe_limits(rule), boxes);
			}
		}
		_add_card(container, Ref<ResponsiveRule>(), TTR("Without a rule"), TTR("values of the container"), boxes);
	}

	now->set_text(vformat(TTR("now %d px, ratio %s"), int(container->get_size().width), ratio_text(container->get_window_aspect_ratio())));

	const Color accent = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	Color card_color = get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor));
	card_color.a *= 0.55;
	const Ref<StyleBoxFlat> plain_style = make_style(card_color, 9, 7, 4);
	const Ref<StyleBoxFlat> used_style = make_style(card_color, 9, 7, 4, accent);
	bool found = false; // The same rule can stand in the list twice.
	for (const Card &card : cards) {
		const bool used = !found && card.rule == container->get_active_rule();
		found = found || used;
		card.used->set_visible(used);
		card.panel->add_theme_style_override(SceneStringName(panel), used ? used_style : plain_style);
	}
}

void ResponsiveLayoutsPreview::_node_renamed(Node *p_node) {
	if (p_node->get_parent() == _get_container()) {
		_queue_update();
	}
}

void ResponsiveLayoutsPreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			get_tree()->connect(SNAME("node_renamed"), callable_mp(this, &ResponsiveLayoutsPreview::_node_renamed));
			_queue_update();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			get_tree()->disconnect(SNAME("node_renamed"), callable_mp(this, &ResponsiveLayoutsPreview::_node_renamed));
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			Color panel_color = get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor));
			panel_color.a *= 0.5;
			back->add_theme_style_override(SceneStringName(panel), make_style(panel_color, 4, 4, 3));
			title->add_theme_font_override(SceneStringName(font), get_theme_font(SNAME("bold"), EditorStringName(EditorFonts)));
			now->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("font_readonly_color"), EditorStringName(Editor)));
			shown.clear();
			_queue_update();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			shown.clear();
			_queue_update();
		} break;
	}
}

void ResponsiveLayoutsPreview::edit(ResponsiveContainer *p_container) {
	container_id = p_container->get_instance_id();
	// The container sorts its children after every change of the rules, the children and its width.
	p_container->connect(SceneStringName(sort_children), callable_mp(this, &ResponsiveLayoutsPreview::_queue_update));
	p_container->connect(SNAME("rule_changed"), callable_mp(this, &ResponsiveLayoutsPreview::_queue_update).unbind(1));
}

ResponsiveLayoutsPreview::ResponsiveLayoutsPreview() {
	set_mouse_filter(MOUSE_FILTER_IGNORE);

	back = memnew(PanelContainer);
	back->set_mouse_filter(MOUSE_FILTER_IGNORE);
	add_child(back);

	VBoxContainer *content = memnew(VBoxContainer);
	content->set_mouse_filter(MOUSE_FILTER_IGNORE);
	content->add_theme_constant_override("separation", 6 * EDSCALE);
	back->add_child(content);

	HBoxContainer *head = memnew(HBoxContainer);
	head->set_mouse_filter(MOUSE_FILTER_IGNORE);
	content->add_child(head);

	title = memnew(Label);
	title->set_text(TTRC("Layouts"));
	title->set_mouse_filter(MOUSE_FILTER_IGNORE);
	head->add_child(title);

	now = memnew(Label);
	now->set_mouse_filter(MOUSE_FILTER_IGNORE);
	now->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	now->set_h_size_flags(SIZE_EXPAND_FILL);
	now->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	now->set_clip_text(true);
	head->add_child(now);

	list = memnew(VBoxContainer);
	list->set_mouse_filter(MOUSE_FILTER_IGNORE);
	list->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Names of nodes and rules stay as they are.
	list->add_theme_constant_override("separation", 6 * EDSCALE);
	content->add_child(list);
}

bool EditorInspectorPluginResponsiveContainer::can_handle(Object *p_object) {
	return Object::cast_to<ResponsiveContainer>(p_object) != nullptr;
}

bool EditorInspectorPluginResponsiveContainer::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "rules") {
		ResponsiveLayoutsPreview *preview = memnew(ResponsiveLayoutsPreview);
		preview->edit(Object::cast_to<ResponsiveContainer>(p_object));
		add_property_editor(p_path, preview, true); // Below the list.
	}
	return false;
}

ResponsiveContainerEditorPlugin::ResponsiveContainerEditorPlugin() {
	Ref<EditorInspectorPluginResponsiveContainer> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
