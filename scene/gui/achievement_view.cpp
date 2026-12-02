/**************************************************************************/
/*  achievement_view.cpp                                                  */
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

#include "achievement_view.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/achievement_item.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/main/achievements_server.h"
#include "scene/theme/theme_db.h"

void AchievementView::_queue_rebuild() {
	// Deferred: the items being replaced may still be listening to the signal that is being emitted.
	if (!rebuild_queued) {
		rebuild_queued = true;
		callable_mp(this, &AchievementView::_rebuild).call_deferred();
	}
}

void AchievementView::_rebuild() {
	rebuild_queued = false;
	while (list->get_child_count() > 0) {
		Node *child = list->get_child(0);
		list->remove_child(child);
		memdelete(child);
	}
	AchievementsServer *server = AchievementsServer::get_singleton();
	if (!server) {
		return;
	}

	struct Row {
		String category;
		int order = 0;
		StringName id;
	};
	struct RowOrder {
		_FORCE_INLINE_ bool operator()(const Row &p_a, const Row &p_b) const {
			if (p_a.category != p_b.category) {
				return p_a.category.naturalnocasecmp_to(p_b.category) < 0;
			}
			if (p_a.order != p_b.order) {
				return p_a.order < p_b.order;
			}
			return String(p_a.id) < String(p_b.id);
		}
	};
	LocalVector<Row> rows;
	const TypedArray<StringName> ids = server->get_achievement_ids();
	for (int i = 0; i < ids.size(); i++) {
		const StringName id = ids[i];
		const bool unlocked = server->is_unlocked(id);
		if ((filter == FILTER_UNLOCKED && !unlocked) || (filter == FILTER_LOCKED && unlocked)) {
			continue;
		}
		const Ref<Achievement> definition = server->get_achievement(id);
		rows.push_back(Row{ definition->get_category(), definition->get_order(), id });
	}
	rows.sort_custom<RowOrder>();

	String category;
	for (uint32_t i = 0; i < rows.size(); i++) {
		if (!rows[i].category.is_empty() && (i == 0 || rows[i].category != category)) {
			Label *title = memnew(Label);
			title->set_theme_type_variation(SNAME("HeaderSmall"));
			title->set_text(rows[i].category); // Translated by the label.
			list->add_child(title);
		}
		category = rows[i].category;
		AchievementItem *item = memnew(AchievementItem);
		item->set_achievement(rows[i].id);
		list->add_child(item);
	}
}

void AchievementView::_state_changed(const StringName &p_id) {
	if (filter != FILTER_ALL) {
		_queue_rebuild();
	}
}

void AchievementView::_connect_server(bool p_connect) {
	AchievementsServer *server = AchievementsServer::get_singleton();
	if (!server) {
		return;
	}
	const Callable state = callable_mp(this, &AchievementView::_state_changed);
	const Callable rebuild = callable_mp(this, &AchievementView::_queue_rebuild);
	if (p_connect) {
		server->connect(SNAME("achievement_unlocked"), state.unbind(1));
		server->connect(SNAME("achievement_reset"), state);
		server->connect(SNAME("achievements_loaded"), rebuild.unbind(1));
		server->connect(SNAME("achievements_unloaded"), rebuild.unbind(1));
		server->connect(SNAME("loaded"), rebuild);
	} else {
		server->disconnect(SNAME("achievement_unlocked"), state.unbind(1));
		server->disconnect(SNAME("achievement_reset"), state);
		server->disconnect(SNAME("achievements_loaded"), rebuild.unbind(1));
		server->disconnect(SNAME("achievements_unloaded"), rebuild.unbind(1));
		server->disconnect(SNAME("loaded"), rebuild);
	}
}

void AchievementView::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_connect_server(true);
			_rebuild();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_connect_server(false);
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			list->add_theme_constant_override(SNAME("separation"), theme_cache.separation);
		} break;
	}
}

void AchievementView::set_filter(FilterMode p_filter) {
	ERR_FAIL_INDEX(p_filter, 3);
	filter = p_filter;
	if (is_inside_tree()) {
		_rebuild();
	}
}

void AchievementView::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_filter", "filter"), &AchievementView::set_filter);
	ClassDB::bind_method(D_METHOD("get_filter"), &AchievementView::get_filter);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "filter", PROPERTY_HINT_ENUM, "All,Unlocked,Locked"), "set_filter", "get_filter");

	BIND_ENUM_CONSTANT(FILTER_ALL);
	BIND_ENUM_CONSTANT(FILTER_UNLOCKED);
	BIND_ENUM_CONSTANT(FILTER_LOCKED);

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, AchievementView, separation);
}

AchievementView::AchievementView() {
	set_horizontal_scroll_mode(SCROLL_MODE_DISABLED);
	list = memnew(VBoxContainer);
	list->set_h_size_flags(SIZE_EXPAND_FILL);
	add_child(list, false, INTERNAL_MODE_FRONT);
}
