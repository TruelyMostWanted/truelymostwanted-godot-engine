/**************************************************************************/
/*  locale_dialog.h                                                       */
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

#include "scene/gui/dialogs.h"

class LocalePicker;

// A ConfirmationDialog around a LocalePicker (#789). OK, or activating an entry, emits `locale_selected` with the
// picked locale and closes the dialog. The dialog never changes the language itself.
class LocaleDialog : public ConfirmationDialog {
	GDCLASS(LocaleDialog, ConfirmationDialog);

	LocalePicker *picker = nullptr;

	void _picker_selected(const String &p_locale);
	void _picker_activated(const String &p_locale);

protected:
	virtual void _post_popup() override;
	virtual void ok_pressed() override;
	static void _bind_methods();

public:
	LocalePicker *get_picker() const;
	void set_locale(const String &p_locale);
	String get_locale() const;
	void set_project_locales_only(bool p_only);
	bool is_project_locales_only() const;
	void set_show_native_names(bool p_show);
	bool is_showing_native_names() const;

	void popup_locale_dialog();

	LocaleDialog();
};
