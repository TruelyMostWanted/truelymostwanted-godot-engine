/**************************************************************************/
/*  locale_picker.cpp                                                     */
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

#include "locale_picker.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "core/templates/hash_set.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/locale_option_button.h"
#include "scene/theme/theme_db.h"
#include "servers/settings/language_settings_server.h"

// The country part of a locale (`de_AT`, `zh_Hans_CN`), or an empty string.
static String _get_country_part(const String &p_locale) {
	const PackedStringArray parts = p_locale.split("_");
	for (int idx = 1; idx < parts.size(); idx++) {
		const String &part = parts[idx];
		if ((part.length() == 2 && part.to_upper() == part) || (part.length() == 3 && part.is_numeric())) {
			return part;
		}
	}
	return String();
}

// Country names in their own language, for the countries of the native language names. Others keep the English name.
static const char *native_country_names[][2] = {
	{ "AT", "Österreich" },
	{ "BR", "Brasil" },
	{ "CH", "Schweiz" },
	{ "CN", "中国" },
	{ "CZ", "Česko" },
	{ "DE", "Deutschland" },
	{ "DK", "Danmark" },
	{ "ES", "España" },
	{ "FI", "Suomi" },
	{ "FR", "France" },
	{ "GR", "Ελλάδα" },
	{ "HU", "Magyarország" },
	{ "IT", "Italia" },
	{ "JP", "日本" },
	{ "KR", "대한민국" },
	{ "NL", "Nederland" },
	{ "NO", "Norge" },
	{ "PL", "Polska" },
	{ "PT", "Portugal" },
	{ "RO", "România" },
	{ "RU", "Россия" },
	{ "SE", "Sverige" },
	{ "TR", "Türkiye" },
	{ "TW", "臺灣" },
	{ "UA", "Україна" },
};

static String _get_native_country_name(const String &p_code, const String &p_fallback) {
	for (const auto &entry : native_country_names) {
		if (p_code == entry[0]) {
			return String::utf8(entry[1]);
		}
	}
	return p_fallback;
}

bool LocalePicker::EntryComparator::operator()(const Entry &p_a, const Entry &p_b) const {
	const int order = p_a.name.naturalnocasecmp_to(p_b.name);
	return order != 0 ? order < 0 : p_a.code < p_b.code;
}

PackedStringArray LocalePicker::_get_project_locales() const {
	return LanguageSettingsServer::get_available_locales_for(StringName());
}

Vector<LocalePicker::Entry> LocalePicker::_get_languages() const {
	const TranslationServer *translation_server = TranslationServer::get_singleton();
	Vector<String> codes;
	if (project_locales_only) {
		HashSet<String> seen;
		for (const String &locale : _get_project_locales()) {
			const String code = locale.get_slicec('_', 0);
			if (!code.is_empty() && !seen.has(code)) {
				seen.insert(code);
				codes.push_back(code);
			}
		}
	} else if (translation_server != nullptr) {
		codes = translation_server->get_all_languages();
	}
	Vector<Entry> entries;
	for (const String &code : codes) {
		const String name = translation_server != nullptr ? translation_server->get_language_name(code) : String();
		const String english_name = atr(name.is_empty() ? code : name);
		// Native names stay as they are: the lists do not translate their items.
		entries.push_back({ code, show_native_names ? LocaleOptionButton::get_native_name(code) : english_name, english_name });
	}
	entries.sort_custom<EntryComparator>();
	return entries;
}

Vector<LocalePicker::Entry> LocalePicker::_get_countries(bool &r_has_default) const {
	const TranslationServer *translation_server = TranslationServer::get_singleton();
	Vector<String> codes;
	r_has_default = true;
	if (project_locales_only) {
		HashSet<String> seen;
		for (const String &locale : _get_project_locales()) {
			if (locale.get_slicec('_', 0) != language) {
				continue;
			}
			const String code = _get_country_part(locale);
			if (code.is_empty()) {
				continue;
			}
			if (!seen.has(code)) {
				seen.insert(code);
				codes.push_back(code);
			}
		}
		// The language alone is a choice only if the project has it alone (or has no country of it).
		r_has_default = codes.is_empty() || _get_project_locales().has(language);
	} else if (translation_server != nullptr) {
		codes = translation_server->get_all_countries();
	}
	Vector<Entry> entries;
	for (const String &code : codes) {
		const String name = translation_server != nullptr ? translation_server->get_country_name(code) : String();
		const String english_name = atr(name.is_empty() ? code : name);
		entries.push_back({ code, show_native_names ? _get_native_country_name(code, english_name) : english_name, english_name });
	}
	entries.sort_custom<EntryComparator>();
	return entries;
}

void LocalePicker::_fill_list(ItemList *p_list, const Vector<Entry> &p_entries, const String &p_selected, bool p_with_default) {
	const String needle = filter->get_text().strip_edges();
	p_list->clear();
	if (p_with_default) {
		p_list->add_item(atr(TTRC("[Default]")));
		p_list->set_item_metadata(0, String());
		if (p_selected.is_empty()) {
			p_list->select(0);
		}
	}
	for (const Entry &entry : p_entries) {
		if (!needle.is_empty() && entry.name.findn(needle) < 0 && entry.english_name.findn(needle) < 0 && entry.code.findn(needle) < 0) {
			continue;
		}
		const int idx = p_list->add_item(entry.name);
		p_list->set_item_metadata(idx, entry.code);
		p_list->set_item_tooltip(idx, entry.code);
		if (entry.code == p_selected) {
			p_list->select(idx);
			p_list->ensure_current_is_visible();
		}
	}
}

void LocalePicker::_rebuild_languages() {
	_fill_list(language_list, _get_languages(), language, false);
	// A filter that matches nothing leaves both lists empty: say so.
	empty_label->set_visible(language_list->get_item_count() == 0 && !filter->get_text().strip_edges().is_empty());
}

void LocalePicker::_rebuild_countries() {
	bool has_default = true;
	const Vector<Entry> entries = _get_countries(has_default);
	if (!has_default && country.is_empty() && !entries.is_empty()) {
		country = entries[0].code;
	}
	_fill_list(country_list, entries, country, has_default);
}

void LocalePicker::_update_texts() {
	language_label->set_text(TTRC("Language"));
	country_label->set_text(TTRC("Country"));
	filter->set_placeholder(TTRC("Filter"));
	filter->set_tooltip_text(TTRC("Filter by name or code (de, de_AT)."));
	empty_label->set_text(TTRC("No matching locales."));
	filter->set_accessibility_name(TTRC("Filter"));
	language_list->set_accessibility_name(TTRC("Language"));
	country_list->set_accessibility_name(TTRC("Country"));
}

void LocalePicker::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
		case NOTIFICATION_TRANSLATION_CHANGED: {
			refresh();
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			lists->add_theme_constant_override(SNAME("separation"), theme_cache.list_separation);
			const Size2 list_size(theme_cache.list_minimum_size, theme_cache.list_minimum_size);
			language_list->set_custom_minimum_size(list_size);
			country_list->set_custom_minimum_size(list_size);
		} break;
	}
}

void LocalePicker::_filter_changed(const String &p_text) {
	refresh();
}

void LocalePicker::_filter_gui_input(const Ref<InputEvent> &p_event) {
	// The line edit uses Down for the caret (ui_text_caret_down), so the focus neighbor would never be reached.
	if (p_event->is_action_pressed("ui_text_caret_down", true) || p_event->is_action_pressed("ui_down", true)) {
		language_list->grab_focus();
		filter->accept_event();
	}
}

void LocalePicker::_language_selected(int p_idx) {
	language = String(language_list->get_item_metadata(p_idx));
	country = String();
	_rebuild_countries();
	emit_signal(SNAME("locale_selected"), get_locale());
}

void LocalePicker::_country_selected(int p_idx) {
	country = String(country_list->get_item_metadata(p_idx));
	emit_signal(SNAME("locale_selected"), get_locale());
}

void LocalePicker::_item_activated(int p_idx) {
	if (!language.is_empty()) {
		emit_signal(SNAME("locale_activated"), get_locale());
	}
}

void LocalePicker::set_locale(const String &p_locale) {
	const TranslationServer *translation_server = TranslationServer::get_singleton();
	const String locale = translation_server != nullptr ? translation_server->standardize_locale(p_locale) : p_locale;
	language = locale.get_slicec('_', 0);
	country = _get_country_part(locale);
	refresh();
}

String LocalePicker::get_locale() const {
	if (language.is_empty()) {
		return String();
	}
	return country.is_empty() ? language : language + "_" + country;
}

String LocalePicker::get_language() const {
	return language;
}

String LocalePicker::get_country() const {
	return country;
}

void LocalePicker::set_project_locales_only(bool p_only) {
	if (project_locales_only != p_only) {
		project_locales_only = p_only;
		refresh();
	}
}

bool LocalePicker::is_project_locales_only() const {
	return project_locales_only;
}

void LocalePicker::set_show_native_names(bool p_show) {
	if (show_native_names != p_show) {
		show_native_names = p_show;
		refresh();
	}
}

bool LocalePicker::is_showing_native_names() const {
	return show_native_names;
}

void LocalePicker::set_filter_text(const String &p_text) {
	// `set_text()` does not emit `text_changed`.
	filter->set_text(p_text);
	refresh();
}

String LocalePicker::get_filter_text() const {
	return filter->get_text();
}

void LocalePicker::refresh() {
	_rebuild_languages();
	_rebuild_countries();
}

void LocalePicker::focus_language_list() {
	language_list->grab_focus();
}

PackedStringArray LocalePicker::get_language_codes() const {
	PackedStringArray codes;
	for (int idx = 0; idx < language_list->get_item_count(); idx++) {
		codes.push_back(language_list->get_item_metadata(idx));
	}
	return codes;
}

PackedStringArray LocalePicker::get_country_codes() const {
	PackedStringArray codes;
	for (int idx = 0; idx < country_list->get_item_count(); idx++) {
		codes.push_back(country_list->get_item_metadata(idx));
	}
	return codes;
}

void LocalePicker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_locale", "locale"), &LocalePicker::set_locale);
	ClassDB::bind_method(D_METHOD("get_locale"), &LocalePicker::get_locale);
	ClassDB::bind_method(D_METHOD("get_language"), &LocalePicker::get_language);
	ClassDB::bind_method(D_METHOD("get_country"), &LocalePicker::get_country);
	ClassDB::bind_method(D_METHOD("set_project_locales_only", "only"), &LocalePicker::set_project_locales_only);
	ClassDB::bind_method(D_METHOD("is_project_locales_only"), &LocalePicker::is_project_locales_only);
	ClassDB::bind_method(D_METHOD("set_show_native_names", "show"), &LocalePicker::set_show_native_names);
	ClassDB::bind_method(D_METHOD("is_showing_native_names"), &LocalePicker::is_showing_native_names);
	ClassDB::bind_method(D_METHOD("set_filter_text", "text"), &LocalePicker::set_filter_text);
	ClassDB::bind_method(D_METHOD("get_filter_text"), &LocalePicker::get_filter_text);

	ClassDB::bind_method(D_METHOD("refresh"), &LocalePicker::refresh);
	ClassDB::bind_method(D_METHOD("focus_language_list"), &LocalePicker::focus_language_list);
	ClassDB::bind_method(D_METHOD("get_language_codes"), &LocalePicker::get_language_codes);
	ClassDB::bind_method(D_METHOD("get_country_codes"), &LocalePicker::get_country_codes);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "locale"), "set_locale", "get_locale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "project_locales_only"), "set_project_locales_only", "is_project_locales_only");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_native_names"), "set_show_native_names", "is_showing_native_names");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "filter_text"), "set_filter_text", "get_filter_text");

	ADD_SIGNAL(MethodInfo("locale_selected", PropertyInfo(Variant::STRING, "locale")));
	ADD_SIGNAL(MethodInfo("locale_activated", PropertyInfo(Variant::STRING, "locale")));

	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_CONSTANT, LocalePicker, list_separation, "list_separation");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_CONSTANT, LocalePicker, list_minimum_size, "list_minimum_size");
}

LocalePicker::LocalePicker() {
	filter = memnew(LineEdit);
	filter->set_clear_button_enabled(true);
	filter->connect(SceneStringName(text_changed), callable_mp(this, &LocalePicker::_filter_changed));
	filter->connect(SceneStringName(gui_input), callable_mp(this, &LocalePicker::_filter_gui_input));
	add_child(filter);

	empty_label = memnew(Label);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_visible(false);
	add_child(empty_label);

	lists = memnew(HBoxContainer);
	lists->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(lists);

	VBoxContainer *language_box = memnew(VBoxContainer);
	language_box->set_h_size_flags(SIZE_EXPAND_FILL);
	lists->add_child(language_box);
	language_label = memnew(Label);
	language_box->add_child(language_label);
	language_list = memnew(ItemList);
	language_list->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	language_list->set_v_size_flags(SIZE_EXPAND_FILL);
	language_list->connect(SceneStringName(item_selected), callable_mp(this, &LocalePicker::_language_selected));
	language_list->connect(SNAME("item_activated"), callable_mp(this, &LocalePicker::_item_activated));
	language_box->add_child(language_list);

	VBoxContainer *country_box = memnew(VBoxContainer);
	country_box->set_h_size_flags(SIZE_EXPAND_FILL);
	lists->add_child(country_box);
	country_label = memnew(Label);
	country_box->add_child(country_label);
	country_list = memnew(ItemList);
	country_list->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	country_list->set_v_size_flags(SIZE_EXPAND_FILL);
	country_list->connect(SceneStringName(item_selected), callable_mp(this, &LocalePicker::_country_selected));
	country_list->connect(SNAME("item_activated"), callable_mp(this, &LocalePicker::_item_activated));
	country_box->add_child(country_list);

	// Keyboard and gamepad: up and down move inside a list, the other directions move between the controls.
	filter->set_focus_neighbor(SIDE_BOTTOM, filter->get_path_to(language_list));
	language_list->set_focus_neighbor(SIDE_TOP, language_list->get_path_to(filter));
	language_list->set_focus_neighbor(SIDE_RIGHT, language_list->get_path_to(country_list));
	country_list->set_focus_neighbor(SIDE_TOP, country_list->get_path_to(filter));
	country_list->set_focus_neighbor(SIDE_LEFT, country_list->get_path_to(language_list));
	// Tab: filter, languages, countries.
	filter->set_focus_next(filter->get_path_to(language_list));
	language_list->set_focus_previous(language_list->get_path_to(filter));
	language_list->set_focus_next(language_list->get_path_to(country_list));
	country_list->set_focus_previous(country_list->get_path_to(language_list));

	_update_texts();
}
