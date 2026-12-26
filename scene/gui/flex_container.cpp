/**************************************************************************/
/*  flex_container.cpp                                                    */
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

#include "flex_container.h"

#include "core/object/class_db.h"
#include "scene/theme/theme_db.h"

// FlexContainer::AlignMode maps onto Control::FlexAlign (without Auto) by offset.
static_assert(int(Control::FLEX_ALIGN_START) - int(FlexContainer::ALIGN_START) == 1);
static_assert(int(Control::FLEX_ALIGN_CENTER) - int(FlexContainer::ALIGN_CENTER) == 1);
static_assert(int(Control::FLEX_ALIGN_END) - int(FlexContainer::ALIGN_END) == 1);
static_assert(int(Control::FLEX_ALIGN_STRETCH) - int(FlexContainer::ALIGN_STRETCH) == 1);

namespace {

struct FlexItem {
	Control *control = nullptr;
	real_t base = 0; // Flex basis clamped to the minimum and maximum size.
	real_t min_main = 0;
	real_t max_main = -1;
	real_t grow = 0;
	real_t shrink = 0;
	real_t main_size = 0;
	real_t min_cross = 0;
	real_t max_cross = -1;
	real_t cross_size = 0;
	bool frozen = false;
	Control::FlexAlign align = Control::FLEX_ALIGN_START;
};

struct FlexLine {
	int first = 0;
	int count = 0;
	real_t cross_size = 0;
	real_t cross_offset = 0;
};

// Distributes the space over the items of one line: grow while there is space left, shrink (down to the minimum size) when the items do not fit.
void _resolve_line(FlexItem *p_items, int p_count, real_t p_space) {
	real_t used = 0;
	for (int i = 0; i < p_count; i++) {
		p_items[i].main_size = p_items[i].base;
		p_items[i].frozen = false;
		used += p_items[i].base;
	}

	const bool growing = p_space > used;
	for (int pass = 0; pass <= p_count; pass++) {
		real_t weight_total = 0;
		real_t fixed = 0;
		for (int i = 0; i < p_count; i++) {
			const FlexItem &item = p_items[i];
			const real_t weight = growing ? item.grow : item.shrink * item.base;
			if (!item.frozen && weight > 0) {
				weight_total += weight;
				fixed += item.base;
			} else {
				fixed += item.main_size;
			}
		}
		if (weight_total <= 0) {
			return;
		}

		const real_t delta = p_space - fixed; // Positive: grow, negative: shrink.
		bool violated = false;
		for (int i = 0; i < p_count; i++) {
			FlexItem &item = p_items[i];
			const real_t weight = growing ? item.grow : item.shrink * item.base;
			if (item.frozen || weight <= 0) {
				continue;
			}
			const real_t target = item.base + delta * weight / weight_total;
			if (growing && item.max_main >= 0 && target > item.max_main) {
				item.main_size = item.max_main;
				item.frozen = true;
				violated = true;
			} else if (!growing && target < item.min_main) {
				item.main_size = item.min_main;
				item.frozen = true;
				violated = true;
			} else {
				item.main_size = target;
			}
		}
		if (!violated) {
			return;
		}
	}
}

} // namespace

FlexContainer::FlexLayout FlexContainer::_get_own_layout() const {
	FlexLayout layout;
	layout.direction = direction;
	layout.wrap = wrap;
	layout.justify = justify;
	layout.align_items = align_items;
	layout.gap = theme_cache.gap;
	layout.line_gap = theme_cache.line_gap;
	return layout;
}

FlexContainer::FlexLayout FlexContainer::_get_used_layout() const {
	return _get_own_layout();
}

void FlexContainer::_resort() {
	// Avoid resorting if invisible.
	if (!is_visible_in_tree()) {
		return;
	}

	const FlexLayout layout = _get_used_layout();
	const bool vertical = layout.is_vertical();
	const bool rtl = is_layout_rtl();
	const int main_axis = vertical ? 1 : 0;
	const int cross_axis = vertical ? 0 : 1;
	const Size2 container_size = get_size();
	const real_t avail_main = container_size[main_axis];
	const real_t avail_cross = container_size[cross_axis];

	Vector<FlexItem> items;
	for (int i = 0; i < get_child_count(); i++) {
		Control *c = as_sortable_control(get_child(i));
		if (!c) {
			continue;
		}

		const Size2 min_size = c->get_bound_minimum_size().ceil();
		const Size2 desired_size = c->get_bound_desired_size().ceil();
		const Size2 max_size = c->get_combined_maximum_size().floor();
		const BitField<Control::SizeFlags> main_flags = vertical ? c->get_v_size_flags() : c->get_h_size_flags();

		FlexItem item;
		item.control = c;
		item.min_main = min_size[main_axis];
		item.max_main = max_size[main_axis] >= 0 ? MAX(max_size[main_axis], item.min_main) : -1;
		item.min_cross = min_size[cross_axis];
		item.max_cross = max_size[cross_axis] >= 0 ? MAX(max_size[cross_axis], item.min_cross) : -1;

		real_t basis = c->get_flex_basis() >= 0 ? c->get_flex_basis() : desired_size[main_axis];
		basis = MAX(basis, item.min_main);
		item.base = item.max_main >= 0 ? MIN(basis, item.max_main) : basis;

		if (main_flags.has_flag(SIZE_EXPAND)) {
			item.grow = c->get_stretch_ratio();
			if (item.max_main >= 0 && main_flags.has_flag(SIZE_MAXIMIZE)) {
				item.grow *= MAXIMIZE_STRETCH_FACTOR;
			}
		}
		item.shrink = c->get_flex_shrink();

		real_t cross = MAX(desired_size[cross_axis], item.min_cross);
		item.cross_size = item.max_cross >= 0 ? MIN(cross, item.max_cross) : cross;

		Control::FlexAlign align = c->get_flex_align_self();
		if (align == Control::FLEX_ALIGN_AUTO) {
			align = Control::FlexAlign(int(Control::FLEX_ALIGN_START) + int(layout.align_items));
		}
		item.align = align;
		items.push_back(item);
	}

	// Break the items into lines.
	Vector<FlexLine> lines;
	const int gap = layout.gap;
	if (layout.wrap == WRAP_NONE) {
		if (!items.is_empty()) {
			FlexLine line;
			line.count = items.size();
			lines.push_back(line);
		}
	} else {
		FlexLine line;
		real_t used = 0;
		for (int i = 0; i < items.size(); i++) {
			if (line.count > 0 && used + gap + items[i].base > avail_main) {
				lines.push_back(line);
				line = FlexLine();
				line.first = i;
				used = 0;
			}
			used += (line.count > 0 ? gap : 0) + items[i].base;
			line.count++;
		}
		if (line.count > 0) {
			lines.push_back(line);
		}
	}

	// Cross size and offset of every line.
	real_t cross_total = 0;
	for (int l = 0; l < lines.size(); l++) {
		FlexLine &line = lines.write[l];
		if (layout.wrap == WRAP_NONE) {
			line.cross_size = avail_cross;
		} else {
			for (int i = 0; i < line.count; i++) {
				line.cross_size = MAX(line.cross_size, items[line.first + i].cross_size);
			}
		}
		line.cross_offset = cross_total;
		cross_total += line.cross_size + layout.line_gap;
	}
	if (!lines.is_empty()) {
		cross_total -= layout.line_gap;
	}

	const bool main_mirror = (layout.direction == DIRECTION_ROW_REVERSE || layout.direction == DIRECTION_COLUMN_REVERSE) != (!vertical && rtl);
	const bool cross_mirror = (layout.wrap == WRAP_REVERSE) != (vertical && rtl);

	for (int l = 0; l < lines.size(); l++) {
		const FlexLine &line = lines[l];
		FlexItem *line_items = items.ptrw() + line.first;
		const real_t gaps_total = real_t(gap) * (line.count - 1);
		_resolve_line(line_items, line.count, avail_main - gaps_total);

		real_t used = gaps_total;
		for (int i = 0; i < line.count; i++) {
			used += line_items[i].main_size;
		}
		const real_t free_space = MAX(real_t(0), avail_main - used);

		real_t offset = 0;
		real_t extra = 0;
		switch (layout.justify) {
			case JUSTIFY_START:
				break;
			case JUSTIFY_CENTER:
				offset = free_space / 2;
				break;
			case JUSTIFY_END:
				offset = free_space;
				break;
			case JUSTIFY_SPACE_BETWEEN:
				if (line.count > 1) {
					extra = free_space / (line.count - 1);
				}
				break;
			case JUSTIFY_SPACE_AROUND:
				extra = free_space / line.count;
				offset = extra / 2;
				break;
			case JUSTIFY_SPACE_EVENLY:
				extra = free_space / (line.count + 1);
				offset = extra;
				break;
		}

		real_t pos = offset;
		for (int i = 0; i < line.count; i++) {
			const FlexItem &item = line_items[i];

			real_t main_start = pos;
			real_t main_end = pos + item.main_size;
			pos = main_end + gap + extra;

			real_t cross_size = item.cross_size;
			if (item.align == Control::FLEX_ALIGN_STRETCH) {
				cross_size = line.cross_size;
				if (item.max_cross >= 0) {
					cross_size = MIN(cross_size, item.max_cross);
				}
			} else {
				cross_size = MIN(cross_size, line.cross_size);
			}
			cross_size = MAX(cross_size, item.min_cross);

			real_t cross_start = line.cross_offset;
			if (item.align == Control::FLEX_ALIGN_CENTER) {
				cross_start += (line.cross_size - cross_size) / 2;
			} else if (item.align == Control::FLEX_ALIGN_END) {
				cross_start += line.cross_size - cross_size;
			}
			real_t cross_end = cross_start + cross_size;

			if (main_mirror) {
				const real_t start = avail_main - main_end;
				main_end = avail_main - main_start;
				main_start = start;
			}
			if (cross_mirror) {
				const real_t start = avail_cross - cross_end;
				cross_end = avail_cross - cross_start;
				cross_start = start;
			}

			// Round the edges, not the sizes, so neighbors never overlap or leave a gap.
			const real_t m0 = Math::round(main_start);
			const real_t m1 = Math::round(main_end);
			const real_t c0 = Math::round(cross_start);
			const real_t c1 = Math::round(cross_end);
			const Rect2 rect = vertical ? Rect2(c0, m0, c1 - c0, m1 - m0) : Rect2(m0, c0, m1 - m0, c1 - c0);
			fit_child_in_rect(item.control, rect);
		}
	}

	const int new_cross = layout.wrap == WRAP_NONE ? 0 : int(Math::ceil(cross_total));
	const bool changed = cached_line_count != lines.size() || cached_cross_size != new_cross;
	cached_line_count = lines.size();
	cached_cross_size = new_cross;
	if (changed) {
		update_minimum_size();
	}
}

FlexContainer::FlexContent FlexContainer::_measure_content(bool p_use_desired_sizes) const {
	FlexContent content;
	for (int i = 0; i < get_child_count(); i++) {
		Control *c = as_sortable_control(get_child(i), SortableVisibilityMode::VISIBLE);
		if (!c) {
			continue;
		}

		const Size2 min_size = c->get_bound_minimum_size().ceil();
		const Size2 max_size = c->get_combined_maximum_size().floor();
		const Size2 cross_size = p_use_desired_sizes ? c->get_bound_desired_size().ceil() : min_size;
		Size2 main_size = cross_size;
		if (p_use_desired_sizes && c->get_flex_basis() >= 0) {
			main_size = min_size.maxf(c->get_flex_basis());
		}
		if (c->get_h_size_flags().has_flag(SIZE_MAXIMIZE) && max_size.x >= 0) {
			main_size.x = max_size.x;
		}
		if (c->get_v_size_flags().has_flag(SIZE_MAXIMIZE) && max_size.y >= 0) {
			main_size.y = max_size.y;
		}

		content.main_sum += main_size;
		content.main_max = content.main_max.max(main_size);
		content.cross_max = content.cross_max.max(cross_size);
		content.count++;
	}
	return content;
}

Size2 FlexContainer::_get_layout_size(const FlexLayout &p_layout, const FlexContent &p_content, real_t p_lines_size) {
	const int main_axis = p_layout.is_vertical() ? 1 : 0;
	const int cross_axis = p_layout.is_vertical() ? 0 : 1;

	Size2 size;
	size[cross_axis] = p_content.cross_max[cross_axis];
	if (p_layout.wrap == WRAP_NONE) {
		size[main_axis] = p_content.main_sum[main_axis];
		if (p_content.count > 1) {
			size[main_axis] += real_t(p_layout.gap) * (p_content.count - 1);
		}
	} else {
		size[main_axis] = p_content.main_max[main_axis];
		size[cross_axis] = MAX(size[cross_axis], p_lines_size);
	}
	return size;
}

Size2 FlexContainer::get_minimum_size() const {
	return _get_layout_size(_get_used_layout(), _measure_content(false), cached_cross_size);
}

Size2 FlexContainer::get_desired_size() const {
	return _get_layout_size(_get_used_layout(), _measure_content(true), cached_cross_size);
}

Vector<int> FlexContainer::get_allowed_size_flags_horizontal() const {
	Vector<int> flags;
	flags.append(SIZE_FILL);
	if (!_get_own_layout().is_vertical()) {
		flags.append(SIZE_EXPAND);
		flags.append(SIZE_MAXIMIZE);
	}
	return flags;
}

Vector<int> FlexContainer::get_allowed_size_flags_vertical() const {
	Vector<int> flags;
	flags.append(SIZE_FILL);
	if (_get_own_layout().is_vertical()) {
		flags.append(SIZE_EXPAND);
		flags.append(SIZE_MAXIMIZE);
	}
	return flags;
}

void FlexContainer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_SORT_CHILDREN: {
			_resort();
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			update_minimum_size();
			queue_sort();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED:
		case NOTIFICATION_LAYOUT_DIRECTION_CHANGED: {
			queue_sort();
		} break;
	}
}

bool FlexContainer::_property_can_revert(const StringName &p_name) const {
	if (p_name == "gap" || p_name == "line_gap") {
		return has_theme_constant_override(p_name);
	}
	return false;
}

bool FlexContainer::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	if (p_name == "gap" || p_name == "line_gap") {
		r_property = -1; // A negative value removes the override.
		return true;
	}
	return false;
}

void FlexContainer::set_direction(DirectionMode p_direction) {
	ERR_FAIL_INDEX(int(p_direction), 4);
	if (direction == p_direction) {
		return;
	}
	direction = p_direction;
	update_minimum_size();
	queue_sort();
}

FlexContainer::DirectionMode FlexContainer::get_direction() const {
	return direction;
}

void FlexContainer::set_wrap(WrapMode p_wrap) {
	ERR_FAIL_INDEX(p_wrap, 3);
	if (wrap == p_wrap) {
		return;
	}
	wrap = p_wrap;
	update_minimum_size();
	queue_sort();
}

FlexContainer::WrapMode FlexContainer::get_wrap() const {
	return wrap;
}

void FlexContainer::set_justify(JustifyMode p_justify) {
	ERR_FAIL_INDEX(p_justify, 6);
	if (justify == p_justify) {
		return;
	}
	justify = p_justify;
	queue_sort();
}

FlexContainer::JustifyMode FlexContainer::get_justify() const {
	return justify;
}

void FlexContainer::set_align_items(AlignMode p_align_items) {
	ERR_FAIL_INDEX(int(p_align_items), 4);
	if (align_items == p_align_items) {
		return;
	}
	align_items = p_align_items;
	queue_sort();
}

FlexContainer::AlignMode FlexContainer::get_align_items() const {
	return align_items;
}

void FlexContainer::set_gap(int p_gap) {
	if (p_gap < 0) {
		remove_theme_constant_override("gap");
	} else {
		add_theme_constant_override("gap", p_gap);
	}
}

int FlexContainer::get_gap() const {
	return get_theme_constant(SNAME("gap"));
}

void FlexContainer::set_line_gap(int p_line_gap) {
	if (p_line_gap < 0) {
		remove_theme_constant_override("line_gap");
	} else {
		add_theme_constant_override("line_gap", p_line_gap);
	}
}

int FlexContainer::get_line_gap() const {
	return get_theme_constant(SNAME("line_gap"));
}

int FlexContainer::get_line_count() const {
	return cached_line_count;
}

void FlexContainer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_direction", "direction"), &FlexContainer::set_direction);
	ClassDB::bind_method(D_METHOD("get_direction"), &FlexContainer::get_direction);
	ClassDB::bind_method(D_METHOD("set_wrap", "wrap"), &FlexContainer::set_wrap);
	ClassDB::bind_method(D_METHOD("get_wrap"), &FlexContainer::get_wrap);
	ClassDB::bind_method(D_METHOD("set_justify", "justify"), &FlexContainer::set_justify);
	ClassDB::bind_method(D_METHOD("get_justify"), &FlexContainer::get_justify);
	ClassDB::bind_method(D_METHOD("set_align_items", "align_items"), &FlexContainer::set_align_items);
	ClassDB::bind_method(D_METHOD("get_align_items"), &FlexContainer::get_align_items);
	ClassDB::bind_method(D_METHOD("set_gap", "gap"), &FlexContainer::set_gap);
	ClassDB::bind_method(D_METHOD("get_gap"), &FlexContainer::get_gap);
	ClassDB::bind_method(D_METHOD("set_line_gap", "line_gap"), &FlexContainer::set_line_gap);
	ClassDB::bind_method(D_METHOD("get_line_gap"), &FlexContainer::get_line_gap);
	ClassDB::bind_method(D_METHOD("get_line_count"), &FlexContainer::get_line_count);

	BIND_ENUM_CONSTANT(DIRECTION_ROW);
	BIND_ENUM_CONSTANT(DIRECTION_ROW_REVERSE);
	BIND_ENUM_CONSTANT(DIRECTION_COLUMN);
	BIND_ENUM_CONSTANT(DIRECTION_COLUMN_REVERSE);
	BIND_ENUM_CONSTANT(WRAP_NONE);
	BIND_ENUM_CONSTANT(WRAP_WRAP);
	BIND_ENUM_CONSTANT(WRAP_REVERSE);
	BIND_ENUM_CONSTANT(JUSTIFY_START);
	BIND_ENUM_CONSTANT(JUSTIFY_CENTER);
	BIND_ENUM_CONSTANT(JUSTIFY_END);
	BIND_ENUM_CONSTANT(JUSTIFY_SPACE_BETWEEN);
	BIND_ENUM_CONSTANT(JUSTIFY_SPACE_AROUND);
	BIND_ENUM_CONSTANT(JUSTIFY_SPACE_EVENLY);
	BIND_ENUM_CONSTANT(ALIGN_START);
	BIND_ENUM_CONSTANT(ALIGN_CENTER);
	BIND_ENUM_CONSTANT(ALIGN_END);
	BIND_ENUM_CONSTANT(ALIGN_STRETCH);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "direction", PROPERTY_HINT_ENUM, "Row,Row Reverse,Column,Column Reverse"), "set_direction", "get_direction");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "wrap", PROPERTY_HINT_ENUM, "None,Wrap,Wrap Reverse"), "set_wrap", "get_wrap");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "justify", PROPERTY_HINT_ENUM, "Start,Center,End,Space Between,Space Around,Space Evenly"), "set_justify", "get_justify");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "align_items", PROPERTY_HINT_ENUM, "Start,Center,End,Stretch"), "set_align_items", "get_align_items");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "gap", PROPERTY_HINT_RANGE, "0,128,1,or_greater,suffix:px", PROPERTY_USAGE_EDITOR), "set_gap", "get_gap");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "line_gap", PROPERTY_HINT_RANGE, "0,128,1,or_greater,suffix:px", PROPERTY_USAGE_EDITOR), "set_line_gap", "get_line_gap");

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, FlexContainer, gap);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, FlexContainer, line_gap);
}
