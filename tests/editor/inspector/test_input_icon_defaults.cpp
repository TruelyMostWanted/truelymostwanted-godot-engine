/**************************************************************************/
/*  test_input_icon_defaults.cpp                                          */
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

TEST_FORCE_LINK(test_input_icon_defaults)

#ifdef TOOLS_ENABLED

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "editor/themes/editor_icons.h"
#include "scene/resources/dpi_texture.h"
#include "scene/resources/input_icon_theme.h"
#include "tests/test_utils.h"

namespace TestInputIconDefaults {

TEST_CASE("[InputIconDefaults] A filled theme has the 13 icons of the Input Map") {
	Ref<InputIconTheme> theme;
	theme.instantiate();
	CHECK(theme->get_fallback_key_icon().is_null());

	editor_fill_default_input_icons(theme);

	CHECK(theme->get_fallback_key_icon().is_valid());
	CHECK(theme->get_fallback_mouse_button_icon().is_valid());
	CHECK(theme->get_fallback_joy_button_icon().is_valid());
	CHECK(theme->get_fallback_joy_axis_icon().is_valid());
	CHECK(theme->get_mouse_button_icons().size() == 9);
	for (int i = int(MouseButton::LEFT); i <= int(MouseButton::MB_XBUTTON2); i++) {
		CHECK(theme->get_mouse_button_icon(MouseButton(i)).is_valid());
	}
	// The icons keep their SVG text, so they are saved with the theme.
	Ref<DPITexture> key_icon = theme->get_fallback_key_icon();
	REQUIRE(key_icon.is_valid());
	CHECK(key_icon->get_source().begins_with("<svg"));
	// Nothing for single keys or gamepad buttons.
	CHECK(theme->get_key_icons().is_empty());
	CHECK(theme->get_joy_button_icons().is_empty());
}

TEST_CASE("[InputIconDefaults] A filled theme saves and loads its icons") {
	Ref<InputIconTheme> theme;
	theme.instantiate();
	editor_fill_default_input_icons(theme);

	const String path = TestUtils::get_temp_path("input_icon_defaults.tres");
	REQUIRE(ResourceSaver::save(theme, path) == OK);
	Ref<InputIconTheme> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_fallback_key_icon().is_valid());
	CHECK(loaded->get_fallback_mouse_button_icon().is_valid());
	CHECK(loaded->get_fallback_joy_button_icon().is_valid());
	CHECK(loaded->get_fallback_joy_axis_icon().is_valid());
	CHECK(loaded->get_mouse_button_icons().size() == 9);
	Ref<DPITexture> left = loaded->get_mouse_button_icon(MouseButton::LEFT);
	REQUIRE(left.is_valid());
	CHECK(left->get_source().begins_with("<svg"));
}

TEST_CASE("[InputIconDefaults] The new-resource hook of the editor fills only an InputIconTheme") {
	// The FileSystem dock, the resource picker and the Inspector's "New Resource" all call this hook.
	Ref<InputIconTheme> theme;
	theme.instantiate();
	CHECK(theme->get_fallback_key_icon().is_null());
	editor_fill_new_resource_defaults(theme);
	CHECK(theme->get_fallback_key_icon().is_valid());
	CHECK(theme->get_mouse_button_icons().size() == 9);

	// Other resources are left as they are.
	Ref<Resource> other;
	other.instantiate();
	editor_fill_new_resource_defaults(other);
	CHECK(other->get_name().is_empty());

	// A null resource is ignored without an error.
	editor_fill_new_resource_defaults(Ref<Resource>());
}

} // namespace TestInputIconDefaults

#endif // TOOLS_ENABLED
