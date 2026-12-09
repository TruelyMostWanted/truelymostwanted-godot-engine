/**************************************************************************/
/*  test_locale_picker.cpp                                                */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_locale_picker)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_event.h"
#include "core/string/translation.h"
#include "core/string/translation_server.h"
#include "core/templates/local_vector.h"
#include "scene/gui/item_list.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/locale_dialog.h"
#include "scene/gui/locale_option_button.h"
#include "scene/gui/locale_picker.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"

namespace TestLocalePicker {

// The game has French, Japanese and two German translations.
struct TestSetup {
	TranslationServer *translation_server = TranslationServer::get_singleton();
	String original_locale = translation_server->get_locale();
	LocalVector<Ref<Translation>> translations;

	TestSetup() {
		for (const char *locale : { "fr", "ja", "de_DE", "de_AT" }) {
			Ref<Translation> translation;
			translation.instantiate();
			translation->set_locale(locale);
			translation_server->add_translation(translation);
			translations.push_back(translation);
		}
	}
	~TestSetup() {
		for (const Ref<Translation> &translation : translations) {
			translation_server->remove_translation(translation);
		}
		translation_server->set_locale(original_locale);
	}
};

// The language list and the country list of a picker, in this order.
static ItemList *_get_list(const LocalePicker *p_picker, int p_idx) {
	TypedArray<Node> lists = p_picker->find_children("*", "ItemList", true, false);
	Object *list = lists[p_idx];
	return Object::cast_to<ItemList>(list);
}

TEST_CASE("[SceneTree][LocalePicker] All languages and countries are listed by default") {
	LocalePicker *picker = memnew(LocalePicker);
	SceneTree::get_singleton()->get_root()->add_child(picker);

	CHECK_FALSE(picker->is_project_locales_only());
	const PackedStringArray languages = picker->get_language_codes();
	CHECK(languages.has("de"));
	CHECK(languages.has("fr"));
	CHECK(languages.size() == TranslationServer::get_singleton()->get_all_languages().size());
	// The first entry of the countries is the language alone.
	const PackedStringArray countries = picker->get_country_codes();
	CHECK(countries[0] == "");
	CHECK(countries.has("AT"));
	CHECK(countries.size() == TranslationServer::get_singleton()->get_all_countries().size() + 1);
	CHECK(picker->get_locale() == "");

	memdelete(picker);
}

TEST_CASE("[SceneTree][LocalePicker] The locale is split into language and country") {
	LocalePicker *picker = memnew(LocalePicker);
	SceneTree::get_singleton()->get_root()->add_child(picker);

	picker->set_locale("de-AT");
	CHECK(picker->get_language() == "de");
	CHECK(picker->get_country() == "AT");
	CHECK(picker->get_locale() == "de_AT");
	CHECK(_get_list(picker, 0)->get_selected_items()[0] == picker->get_language_codes().find("de"));
	CHECK(_get_list(picker, 1)->get_selected_items()[0] == picker->get_country_codes().find("AT"));

	picker->set_locale("fr");
	CHECK(picker->get_locale() == "fr");
	CHECK(picker->get_country() == "");
	CHECK(_get_list(picker, 1)->get_selected_items()[0] == 0);

	picker->set_locale("");
	CHECK(picker->get_locale() == "");

	memdelete(picker);
}

TEST_CASE("[SceneTree][LocalePicker] The player's choice comes out as a signal") {
	TestSetup setup;
	LocalePicker *picker = memnew(LocalePicker);
	SceneTree::get_singleton()->get_root()->add_child(picker);
	SIGNAL_WATCH(picker, "locale_selected");
	SIGNAL_WATCH(picker, "locale_activated");

	// Setting it from code is silent.
	picker->set_locale("ja");
	SIGNAL_CHECK_FALSE("locale_selected");

	ItemList *languages = _get_list(picker, 0);
	ItemList *countries = _get_list(picker, 1);
	languages->emit_signal("item_selected", picker->get_language_codes().find("fr"));
	Array arguments;
	arguments.push_back(Array({ "fr" }));
	SIGNAL_CHECK("locale_selected", arguments);
	CHECK(picker->get_locale() == "fr");

	countries->emit_signal("item_selected", picker->get_country_codes().find("CA"));
	arguments.clear();
	arguments.push_back(Array({ "fr_CA" }));
	SIGNAL_CHECK("locale_selected", arguments);

	languages->emit_signal("item_activated", picker->get_language_codes().find("fr"));
	arguments.clear();
	arguments.push_back(Array({ "fr_CA" }));
	SIGNAL_CHECK("locale_activated", arguments);

	// The picker does not change the language of the game.
	CHECK(setup.translation_server->get_locale() == setup.original_locale);

	SIGNAL_UNWATCH(picker, "locale_selected");
	SIGNAL_UNWATCH(picker, "locale_activated");
	memdelete(picker);
}

TEST_CASE("[SceneTree][LocalePicker] The filter limits both lists") {
	LocalePicker *picker = memnew(LocalePicker);
	SceneTree::get_singleton()->get_root()->add_child(picker);

	picker->set_filter_text("fren");
	CHECK(picker->get_filter_text() == "fren");
	CHECK(picker->get_language_codes().has("fr"));
	CHECK_FALSE(picker->get_language_codes().has("de"));
	CHECK_FALSE(picker->get_country_codes().has("AT"));
	// The entry without a country stays.
	CHECK(picker->get_country_codes().has(""));

	picker->set_filter_text("");
	CHECK(picker->get_language_codes().has("de"));

	memdelete(picker);
}

TEST_CASE("[SceneTree][LocalePicker] Countries follow show_native_names, empty filter shows a label") {
	LocalePicker *picker = memnew(LocalePicker);
	SceneTree::get_singleton()->get_root()->add_child(picker);
	ItemList *countries = _get_list(picker, 1);

	int idx = picker->get_country_codes().find("DE");
	CHECK(countries->get_item_text(idx) == String::utf8("Deutschland"));
	picker->set_show_native_names(false);
	idx = picker->get_country_codes().find("DE");
	CHECK(countries->get_item_text(idx) != String::utf8("Deutschland"));

	picker->set_filter_text("qqqqqq");
	CHECK(picker->get_language_codes().is_empty());
	picker->set_filter_text("");
	CHECK_FALSE(picker->get_language_codes().is_empty());

	memdelete(picker);
}

TEST_CASE("[SceneTree][LocalePicker] Languages show their native names") {
	LocalePicker *picker = memnew(LocalePicker);
	SceneTree::get_singleton()->get_root()->add_child(picker);
	ItemList *languages = _get_list(picker, 0);

	CHECK(picker->is_showing_native_names());
	int german = picker->get_language_codes().find("de");
	CHECK(languages->get_item_text(german) == LocaleOptionButton::get_native_name("de"));
	// The filter also finds the language by its English name and its code.
	picker->set_filter_text("german");
	CHECK(picker->get_language_codes().has("de"));
	picker->set_filter_text("");

	picker->set_show_native_names(false);
	CHECK_FALSE(picker->is_showing_native_names());
	german = picker->get_language_codes().find("de");
	CHECK(languages->get_item_text(german) == TranslationServer::get_singleton()->get_language_name("de"));

	LocaleDialog *dialog = memnew(LocaleDialog);
	SceneTree::get_singleton()->get_root()->add_child(dialog);
	CHECK(dialog->is_showing_native_names());
	dialog->set_show_native_names(false);
	CHECK_FALSE(dialog->is_showing_native_names());
	CHECK_FALSE(dialog->get_picker()->is_showing_native_names());

	memdelete(dialog);
	memdelete(picker);
}

TEST_CASE("[SceneTree][LocalePicker] The languages are sorted by the name shown") {
	LocalePicker *picker = memnew(LocalePicker);
	SceneTree::get_singleton()->get_root()->add_child(picker);
	ItemList *languages = _get_list(picker, 0);

	for (const bool native : { true, false }) {
		picker->set_show_native_names(native);
		bool sorted = languages->get_item_count() > 1;
		for (int idx = 1; idx < languages->get_item_count(); idx++) {
			sorted = sorted && languages->get_item_text(idx - 1).naturalnocasecmp_to(languages->get_item_text(idx)) <= 0;
		}
		CHECK(sorted);
	}

	memdelete(picker);
}

TEST_CASE("[SceneTree][LocalePicker] Limiting to the locales of the project") {
	TestSetup setup;
	LocalePicker *picker = memnew(LocalePicker);
	picker->set_project_locales_only(true);
	SceneTree::get_singleton()->get_root()->add_child(picker);

	const PackedStringArray languages = picker->get_language_codes();
	CHECK(languages.has("fr"));
	CHECK(languages.has("ja"));
	CHECK(languages.has("de"));
	CHECK_FALSE(languages.has("zu"));
	CHECK(languages.size() < TranslationServer::get_singleton()->get_all_languages().size());

	// German has only locales with a country: no entry for the language alone.
	picker->set_locale("de_DE");
	const PackedStringArray countries = picker->get_country_codes();
	CHECK(countries.has("DE"));
	CHECK(countries.has("AT"));
	CHECK_FALSE(countries.has("FR"));
	CHECK_FALSE(countries.has(""));
	CHECK(picker->get_locale() == "de_DE");

	// A language without a country of the project has the entry for the language alone.
	picker->set_locale("fr");
	CHECK(picker->get_country_codes().size() == 1);
	CHECK(picker->get_country_codes()[0] == "");

	// Selecting a language starts on the first country when the language alone is no choice.
	_get_list(picker, 0)->emit_signal("item_selected", picker->get_language_codes().find("de"));
	CHECK(picker->get_language() == "de");
	CHECK_FALSE(picker->get_country().is_empty());

	picker->set_project_locales_only(false);
	CHECK(picker->get_language_codes().has("zu"));

	memdelete(picker);
}

TEST_CASE("[SceneTree][LocalePicker] Keyboard and gamepad focus") {
	LocalePicker *picker = memnew(LocalePicker);
	SceneTree::get_singleton()->get_root()->add_child(picker);
	ItemList *languages = _get_list(picker, 0);
	ItemList *countries = _get_list(picker, 1);

	CHECK(languages->get_focus_mode() != Control::FOCUS_NONE);
	CHECK(countries->get_focus_mode() != Control::FOCUS_NONE);
	CHECK(languages->get_node(languages->get_focus_neighbor(SIDE_RIGHT)) == countries);
	CHECK(countries->get_node(countries->get_focus_neighbor(SIDE_LEFT)) == languages);

	picker->focus_language_list();
	CHECK(languages->has_focus());

	// Down in the filter moves to the languages although the line edit uses it for the caret.
	LineEdit *filter = Object::cast_to<LineEdit>(picker->find_children("*", "LineEdit", true, false)[0]);
	filter->grab_focus();
	CHECK(filter->has_focus());
	Ref<InputEventKey> down;
	down.instantiate();
	down->set_keycode(Key::DOWN);
	down->set_pressed(true);
	filter->emit_signal(SceneStringName(gui_input), down);
	CHECK(languages->has_focus());

	// Tab: filter, languages, countries.
	CHECK(filter->get_node(filter->get_focus_next()) == languages);
	CHECK(languages->get_node(languages->get_focus_next()) == countries);
	CHECK(countries->get_node(countries->get_focus_previous()) == languages);

	memdelete(picker);
}

TEST_CASE("[SceneTree][LocaleDialog] The dialog emits the locale on OK") {
	TestSetup setup;
	LocaleDialog *dialog = memnew(LocaleDialog);
	SceneTree::get_singleton()->get_root()->add_child(dialog);
	CHECK(dialog->get_picker() != nullptr);
	CHECK(dialog->get_ok_button()->is_disabled());
	SIGNAL_WATCH(dialog, "locale_selected");

	dialog->set_project_locales_only(true);
	CHECK(dialog->get_picker()->is_project_locales_only());
	dialog->set_locale("fr");
	CHECK(dialog->get_locale() == "fr");
	CHECK_FALSE(dialog->get_ok_button()->is_disabled());

	dialog->get_ok_button()->emit_signal("pressed");
	Array arguments;
	arguments.push_back(Array({ "fr" }));
	SIGNAL_CHECK("locale_selected", arguments);
	CHECK(setup.translation_server->get_locale() == setup.original_locale);

	SIGNAL_UNWATCH(dialog, "locale_selected");
	memdelete(dialog);
}

} // namespace TestLocalePicker

#endif // ADVANCED_GUI_DISABLED
