/**************************************************************************/
/*  locale_dialog.cpp                                                     */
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

#include "locale_dialog.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/locale_picker.h"

void LocaleDialog::_picker_selected(const String &p_locale) {
	get_ok_button()->set_disabled(p_locale.is_empty());
}

void LocaleDialog::_picker_activated(const String &p_locale) {
	if (!p_locale.is_empty()) {
		_ok_pressed();
	}
}

void LocaleDialog::_post_popup() {
	ConfirmationDialog::_post_popup();
	get_ok_button()->set_disabled(picker->get_locale().is_empty());
	picker->focus_language_list();
}

void LocaleDialog::ok_pressed() {
	emit_signal(SNAME("locale_selected"), picker->get_locale());
}

LocalePicker *LocaleDialog::get_picker() const {
	return picker;
}

void LocaleDialog::set_locale(const String &p_locale) {
	picker->set_locale(p_locale);
	get_ok_button()->set_disabled(picker->get_locale().is_empty());
}

String LocaleDialog::get_locale() const {
	return picker->get_locale();
}

void LocaleDialog::set_project_locales_only(bool p_only) {
	picker->set_project_locales_only(p_only);
}

bool LocaleDialog::is_project_locales_only() const {
	return picker->is_project_locales_only();
}

void LocaleDialog::set_show_native_names(bool p_show) {
	picker->set_show_native_names(p_show);
}

bool LocaleDialog::is_showing_native_names() const {
	return picker->is_showing_native_names();
}

void LocaleDialog::popup_locale_dialog() {
	popup_centered_clamped(Size2(640, 480), 0.8);
}

void LocaleDialog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_picker"), &LocaleDialog::get_picker);
	ClassDB::bind_method(D_METHOD("set_locale", "locale"), &LocaleDialog::set_locale);
	ClassDB::bind_method(D_METHOD("get_locale"), &LocaleDialog::get_locale);
	ClassDB::bind_method(D_METHOD("set_project_locales_only", "only"), &LocaleDialog::set_project_locales_only);
	ClassDB::bind_method(D_METHOD("is_project_locales_only"), &LocaleDialog::is_project_locales_only);
	ClassDB::bind_method(D_METHOD("set_show_native_names", "show"), &LocaleDialog::set_show_native_names);
	ClassDB::bind_method(D_METHOD("is_showing_native_names"), &LocaleDialog::is_showing_native_names);
	ClassDB::bind_method(D_METHOD("popup_locale_dialog"), &LocaleDialog::popup_locale_dialog);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "locale"), "set_locale", "get_locale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "project_locales_only"), "set_project_locales_only", "is_project_locales_only");

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_native_names"), "set_show_native_names", "is_showing_native_names");

	ADD_SIGNAL(MethodInfo("locale_selected", PropertyInfo(Variant::STRING, "locale")));
}

LocaleDialog::LocaleDialog() {
	set_title(TTRC("Select a Locale"));
	set_ok_button_text(TTRC("Select"));

	picker = memnew(LocalePicker);
	picker->connect(SNAME("locale_selected"), callable_mp(this, &LocaleDialog::_picker_selected));
	picker->connect(SNAME("locale_activated"), callable_mp(this, &LocaleDialog::_picker_activated));
	add_child(picker);

	get_ok_button()->set_disabled(true);
}
