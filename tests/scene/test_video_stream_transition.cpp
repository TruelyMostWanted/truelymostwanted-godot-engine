/**************************************************************************/
/*  test_video_stream_transition.cpp                                      */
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

TEST_FORCE_LINK(test_video_stream_transition)

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/math_funcs.h"
#include "scene/resources/video_stream_transition.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "editor/editor_string_names.h"
#include "editor/inspector/video_stream_transition_editor_plugin.h"
#include "editor/themes/editor_icons.h"
#include "editor/themes/editor_scale.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/dpi_texture.h"
#endif // TOOLS_ENABLED

namespace TestVideoStreamTransition {

// Counts the errors and warnings while it lives and keeps the text of the last one. The console stays quiet.
struct ErrorText {
	ErrorHandlerList handler;
	String text;
	int count = 0;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		ErrorText *self = static_cast<ErrorText *>(p_self);
		self->text = String::utf8(p_message);
		self->count++;
	}

	String take() {
		const String taken = text;
		text = String();
		return taken;
	}

	ErrorText() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}

	~ErrorText() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static uint32_t get_usage(const Ref<VideoStreamTransition> &p_transition, const String &p_name) {
	List<PropertyInfo> properties;
	p_transition->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_name) {
			return property.usage;
		}
	}
	return 0;
}

static Ref<ShaderMaterial> make_material(const String &p_code) {
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code(p_code);
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(shader);
	return material;
}

TEST_CASE("[VideoStreamTransition] REQ-14 Defaults and constants, the times are seconds") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	CHECK(transition->get_mode() == VideoStreamTransition::MODE_CROSSFADE);
	CHECK(transition->get_duration() == 1.0f);
	CHECK(transition->get_fade_out_duration() == 1.0f);
	CHECK(transition->get_fade_in_duration() == 1.0f);
	CHECK(transition->get_color() == Color(0, 0, 0, 1));
	CHECK(transition->get_material().is_null());

	CHECK(int(VideoStreamTransition::MODE_CUT) == 0);
	CHECK(int(VideoStreamTransition::MODE_CROSSFADE) == 1);
	CHECK(int(VideoStreamTransition::MODE_FADE_OUT_IN) == 2);
	CHECK(int(VideoStreamTransition::MODE_SHADER) == 3);
	CHECK(int(VideoStreamTransition::MODE_MAX) == 4);
}

TEST_CASE("[VideoStreamTransition] REQ-14 The three times are separate values, 0 is allowed") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	transition->set_duration(0.0f);
	transition->set_fade_out_duration(1.5f);
	transition->set_fade_in_duration(2.5f);
	CHECK(transition->get_duration() == 0.0f);
	CHECK(transition->get_fade_out_duration() == 1.5f);
	CHECK(transition->get_fade_in_duration() == 2.5f);

	transition->set_duration(3.0f);
	transition->set_fade_out_duration(0.0f);
	transition->set_fade_in_duration(0.0f);
	CHECK(transition->get_duration() == 3.0f);
	CHECK(transition->get_fade_out_duration() == 0.0f);
	CHECK(transition->get_fade_in_duration() == 0.0f);
}

TEST_CASE("[VideoStreamTransition] REQ-9 Saves only values that differ from the default") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	transition->set_mode(VideoStreamTransition::MODE_FADE_OUT_IN);
	transition->set_fade_out_duration(0.5f);
	transition->set_fade_in_duration(0.5f);

	const String path = TestUtils::get_temp_path("video_stream_transition.tres");
	REQUIRE(ResourceSaver::save(transition, path) == OK);
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.begins_with("[gd_resource type=\"VideoStreamTransition\""));
	CHECK(text.get_slice("[resource]", 1).strip_edges() == "mode = 2\nfade_out_duration = 0.5\nfade_in_duration = 0.5");

	const Ref<VideoStreamTransition> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_mode() == VideoStreamTransition::MODE_FADE_OUT_IN);
	CHECK(loaded->get_duration() == 1.0f);
	CHECK(loaded->get_fade_out_duration() == 0.5f);
	CHECK(loaded->get_fade_in_duration() == 0.5f);
	CHECK(loaded->get_color() == Color(0, 0, 0, 1));
}

TEST_CASE("[VideoStreamTransition] REQ-42 Only the values of the mode are shown, the others stay saved") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	transition->set_duration(1.5f);
	transition->set_fade_out_duration(0.2f);
	transition->set_color(Color(1, 1, 1));

	const Vector<String> all = { "duration", "fade_out_duration", "fade_in_duration", "color", "material" };
	const Vector<String> used[VideoStreamTransition::MODE_MAX] = {
		{},
		{ "duration" },
		{ "fade_out_duration", "fade_in_duration", "color" },
		{ "duration", "material" },
	};
	Array emissions;
	emissions.push_back(Array());
	for (int mode = 0; mode < VideoStreamTransition::MODE_MAX; mode++) {
		CAPTURE(mode);
		SIGNAL_WATCH(*transition, "property_list_changed");
		transition->set_mode(VideoStreamTransition::Mode(mode));
		SIGNAL_CHECK("property_list_changed", emissions);
		SIGNAL_UNWATCH(*transition, "property_list_changed");
		CHECK((get_usage(transition, "mode") & PROPERTY_USAGE_EDITOR) != 0);
		for (const String &name : all) {
			CAPTURE(name);
			CHECK(((get_usage(transition, name) & PROPERTY_USAGE_EDITOR) != 0) == used[mode].has(name));
			CHECK((get_usage(transition, name) & PROPERTY_USAGE_STORAGE) != 0);
		}
	}

	transition->set_mode(VideoStreamTransition::MODE_CUT);
	const String path = TestUtils::get_temp_path("video_stream_transition_cut.tres");
	REQUIRE(ResourceSaver::save(transition, path) == OK);
	const Ref<VideoStreamTransition> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_mode() == VideoStreamTransition::MODE_CUT);
	CHECK(loaded->get_duration() == 1.5f);
	CHECK(loaded->get_fade_out_duration() == 0.2f);
	CHECK(loaded->get_color() == Color(1, 1, 1));
}

TEST_CASE("[VideoStreamTransition] REQ-39 A wrong time or kind gives an error and changes nothing") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	transition->set_duration(1.5f);

	SIGNAL_WATCH(*transition, "changed");
	{
		ErrorText error;
		transition->set_duration(-1.0f);
		CHECK(error.take() == "The change cannot take a negative time: -1 s. Nothing changed.");
		transition->set_fade_out_duration(-1.0f);
		CHECK(error.take() == "The fade out cannot take a negative time: -1 s. Nothing changed.");
		transition->set_fade_in_duration(-0.5f);
		CHECK(error.take() == "The fade in cannot take a negative time: -0.5 s. Nothing changed.");
		transition->set_duration(float(Math::NaN));
		transition->set_fade_out_duration(float(Math::NaN));
		transition->set_fade_in_duration(float(Math::NaN));
		CHECK(error.count == 6);
		error.text = String();
		transition->set("mode", 7);
		CHECK(error.take() == "Unknown mode: 7. Nothing changed.");
		transition->set("mode", int(VideoStreamTransition::MODE_MAX));
		CHECK(error.take() == "Unknown mode: 4. Nothing changed.");
		transition->set("mode", -1);
		CHECK(error.take() == "Unknown mode: -1. Nothing changed.");
	}
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(*transition, "changed");

	CHECK(transition->get_mode() == VideoStreamTransition::MODE_CROSSFADE);
	CHECK(transition->get_duration() == 1.5f);
	CHECK(transition->get_fade_out_duration() == 1.0f);
	CHECK(transition->get_fade_in_duration() == 1.0f);
}

TEST_CASE("[VideoStreamTransition] REQ-39 Only a texture_blit shader can mix two films") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	CHECK_FALSE(transition->is_material_usable());
	Ref<ShaderMaterial> without_shader;
	without_shader.instantiate();
	transition->set_material(without_shader);
	CHECK_FALSE(transition->is_material_usable());
	transition->set_material(make_material("shader_type canvas_item;"));
	CHECK_FALSE(transition->is_material_usable());
	transition->set_material(make_material("shader_type texture_blit;"));
	CHECK(transition->is_material_usable());
}

TEST_CASE("[VideoStreamTransition] Each change emits changed") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	Array emissions;
	emissions.push_back(Array());

	SIGNAL_WATCH(*transition, "changed");
	transition->set_mode(VideoStreamTransition::MODE_SHADER);
	SIGNAL_CHECK("changed", emissions);
	transition->set_duration(1.5f);
	SIGNAL_CHECK("changed", emissions);
	transition->set_fade_out_duration(1.5f);
	SIGNAL_CHECK("changed", emissions);
	transition->set_fade_in_duration(0.0f);
	SIGNAL_CHECK("changed", emissions);
	transition->set_color(Color(1, 1, 1));
	SIGNAL_CHECK("changed", emissions);
	transition->set_material(make_material("shader_type texture_blit;"));
	SIGNAL_CHECK("changed", emissions);
	SIGNAL_UNWATCH(*transition, "changed");
}

#ifdef TOOLS_ENABLED
TEST_CASE("[VideoStreamTransition][Editor] The Inspector says why a crossfade is used") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	// Without a material, but this mode uses none.
	CHECK(VideoStreamTransitionWarning::get_warning(transition).is_empty());

	transition->set_mode(VideoStreamTransition::MODE_SHADER);
	CHECK(VideoStreamTransitionWarning::get_warning(transition) == "Choose a material. A crossfade is used.");
	transition->set_material(make_material("shader_type canvas_item;"));
	CHECK(VideoStreamTransitionWarning::get_warning(transition) == "This shader is no texture_blit shader. A crossfade is used.");
	transition->get_material()->get_shader()->set_code("shader_type texture_blit;");
	CHECK(VideoStreamTransitionWarning::get_warning(transition).is_empty());

	transition->set_material(make_material("shader_type canvas_item;"));
	transition->set_mode(VideoStreamTransition::MODE_CROSSFADE);
	CHECK(VideoStreamTransitionWarning::get_warning(transition).is_empty());
}

TEST_CASE("[VideoStreamTransition][Editor] The warning row can be shown in the Inspector") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	transition->set_mode(VideoStreamTransition::MODE_SHADER);
	VideoStreamTransitionWarning *row = memnew(VideoStreamTransitionWarning(transition));
	// The row gets its theme here. An override of its own at that moment asks for the theme again, without an end (#3093).
	SceneTree::get_singleton()->get_root()->add_child(row);
	CHECK(row->is_visible_in_tree());
	CHECK(row->get_theme_constant("margin_left") == int(8 * EDSCALE));
	CHECK(row->get_theme_constant("margin_right") == int(8 * EDSCALE));
	memdelete(row);
}

TEST_CASE("[VideoStreamTransition][Editor] REQ-41: a saturated editor theme keeps the drawn colors of the preview pictures") {
	Ref<Theme> theme;
	theme.instantiate();
	editor_register_icons(theme, true, 2.0f, 64, 1.0f);
	for (const char *icon_name : { "VideoTransitionPreviewOld", "VideoTransitionPreviewNew" }) {
		CAPTURE(icon_name);
		const Ref<DPITexture> picture = theme->get_icon(icon_name, EditorStringName(EditorIcons));
		REQUIRE(picture.is_valid());
		CHECK(picture->get_saturation() == 1.0f);
	}
}
#endif // TOOLS_ENABLED

} // namespace TestVideoStreamTransition
