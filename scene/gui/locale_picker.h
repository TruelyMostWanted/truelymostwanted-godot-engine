/**************************************************************************/
/*  locale_picker.h                                                       */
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

#pragma once

#include "scene/gui/box_container.h"

class ItemList;
class Label;
class LineEdit;

// A list of languages and a list of countries with a filter (#789), the runtime counterpart of the editor's locale
// dialog. The picked locale is `language` or `language_COUNTRY`; it comes out as `locale_selected` (every change by
// the player) and `locale_activated` (double click, `ui_accept`). The picker never changes the language itself.
// Country names are the English names of TranslationServer, translated with the project's translations (`atr()`).
// Language names are shown in their own language with `show_native_names` (LocaleOptionButton::get_native_name()), countries when a native name is known. With
// `project_locales_only` the lists hold what LanguageSettingsServer::get_available_locales_for() reports.
class LocalePicker : public VBoxContainer {
	GDCLASS(LocalePicker, VBoxContainer);

	struct ThemeCache {
		int list_separation = 0;
		int list_minimum_size = 0;
	} theme_cache;

	LineEdit *filter = nullptr;
	HBoxContainer *lists = nullptr;
	Label *empty_label = nullptr;
	Label *language_label = nullptr;
	Label *country_label = nullptr;
	ItemList *language_list = nullptr;
	ItemList *country_list = nullptr;

	String language;
	String country;
	bool project_locales_only = false;
	bool show_native_names = true;

	struct Entry {
		String code;
		String name;
		String english_name; // Also matched by the filter.
	};
	struct EntryComparator {
		bool operator()(const Entry &p_a, const Entry &p_b) const;
	};

	void _rebuild_languages();
	void _rebuild_countries();
	void _fill_list(ItemList *p_list, const Vector<Entry> &p_entries, const String &p_selected, bool p_with_default);
	Vector<Entry> _get_languages() const;
	Vector<Entry> _get_countries(bool &r_has_default) const;
	PackedStringArray _get_project_locales() const;
	void _update_texts();

	void _filter_changed(const String &p_text);
	void _filter_gui_input(const Ref<InputEvent> &p_event);
	void _language_selected(int p_idx);
	void _country_selected(int p_idx);
	void _item_activated(int p_idx);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_locale(const String &p_locale);
	String get_locale() const;
	String get_language() const;
	String get_country() const;
	void set_project_locales_only(bool p_only);
	bool is_project_locales_only() const;
	void set_show_native_names(bool p_show);
	bool is_showing_native_names() const;
	void set_filter_text(const String &p_text);
	String get_filter_text() const;

	// Rebuilds both lists, for example after catalogs were added.
	void refresh();
	// Gives the focus to the language list (the filter has it first when it is focused by the player).
	void focus_language_list();
	PackedStringArray get_language_codes() const;
	PackedStringArray get_country_codes() const;

	LocalePicker();
};
