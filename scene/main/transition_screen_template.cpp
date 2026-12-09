/**************************************************************************/
/*  transition_screen_template.cpp                                        */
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

#include "core/config/project_settings.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "scene/animation/animation_player.h"
#include "scene/gui/box_container.h"
#include "scene/gui/center_container.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/label.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/load_request_observer.h"
#include "scene/main/transition_screen.h"
#include "scene/resources/animation.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/texture.h"

// Ready-made splash and loading screen scenes (#440). The editor saves them as `.tscn` files to start from; the
// builder lives here (not in the editor) so scripts can create them too.

static void _add_fade_track(const Ref<Animation> &p_animation, const NodePath &p_property, double p_from_time, double p_to_time, float p_from_alpha, float p_to_alpha) {
	const int track = p_animation->add_track(Animation::TYPE_VALUE);
	p_animation->track_set_path(track, p_property);
	p_animation->track_insert_key(track, p_from_time, Color(1, 1, 1, p_from_alpha));
	p_animation->track_insert_key(track, p_to_time, Color(1, 1, 1, p_to_alpha));
}

// The animation covers (intro) or uncovers (outro) the screen itself: the background fades in first and out last.
static Ref<Animation> _make_fade_animation(bool p_intro, double p_length) {
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(p_length);
	const double half = p_length * 0.5;
	if (p_intro) {
		_add_fade_track(animation, NodePath("Background:modulate"), 0.0, half, 0.0f, 1.0f);
		_add_fade_track(animation, NodePath("Content:modulate"), half, p_length, 0.0f, 1.0f);
	} else {
		_add_fade_track(animation, NodePath("Content:modulate"), 0.0, half, 1.0f, 0.0f);
		_add_fade_track(animation, NodePath("Background:modulate"), half, p_length, 1.0f, 0.0f);
	}
	return animation;
}

// Readable on the background: dark text on a light color, light text on a dark one.
static void _style_label(Label *p_label, const Color &p_background, int p_font_size = 0) {
	p_label->add_theme_color_override(SNAME("font_color"), p_background.get_luminance() < 0.5f ? Color(0.9f, 0.9f, 0.9f) : Color(0.1f, 0.1f, 0.1f));
	if (p_font_size > 0) {
		p_label->add_theme_font_size_override(SNAME("font_size"), p_font_size);
	}
}

// Shows the request of the running transition on its parent; in the editor its preview fills the parent.
static void _add_observer(Node *p_parent, Node *p_owner) {
	LoadRequestObserver *observer = memnew(LoadRequestObserver);
	observer->set_name("LoadRequestObserver");
	observer->set_source(LoadRequestObserver::SOURCE_RUNNING_TRANSITION);
	p_parent->add_child(observer);
	observer->set_owner(p_owner);
}

static Ref<Texture2D> _load_project_image(const char *p_setting) {
	const String path = ProjectSettings::get_singleton()->get_setting(p_setting, String());
	if (!path.is_empty() && ResourceLoader::exists(path)) {
		const Ref<Texture2D> texture = ResourceLoader::load(path);
		if (texture.is_valid()) {
			return texture;
		}
	}
	return Ref<Texture2D>();
}

// The loading screen shows the boot image, else the project icon.
static Ref<Texture2D> _get_logo_texture() {
	const Ref<Texture2D> image = _load_project_image("application/boot_splash/image");
	return image.is_valid() ? image : _load_project_image("application/config/icon");
}

// The boot splash scene shows the boot image, else Godot's own boot logo (embedded, no resource path).
Ref<Texture2D> TransitionScreen::_get_splash_logo_texture() {
	const Ref<Texture2D> image = _load_project_image("application/boot_splash/image");
	if (image.is_valid()) {
		return image;
	}
	if (default_boot_logo_png == nullptr) {
		return Ref<Texture2D>();
	}
	Ref<Image> logo = memnew(Image(default_boot_logo_png, default_boot_logo_png_size));
	return ImageTexture::create_from_image(logo);
}

// Maps `application/boot_splash/stretch_mode` (Disabled, Keep, Keep Width, Keep Height, Cover, Ignore) to the logo.
static void _apply_boot_stretch_mode(TextureRect *p_logo, int p_stretch_mode) {
	TextureRect::StretchMode stretch = TextureRect::STRETCH_KEEP_ASPECT_CENTERED;
	TextureRect::ExpandMode expand = TextureRect::EXPAND_IGNORE_SIZE;
	switch (p_stretch_mode) {
		case 0: { // Disabled: the image keeps its size, centered.
			stretch = TextureRect::STRETCH_KEEP_CENTERED;
			expand = TextureRect::EXPAND_KEEP_SIZE;
		} break;
		case 2: { // Keep Width.
			expand = TextureRect::EXPAND_FIT_WIDTH_PROPORTIONAL;
		} break;
		case 3: { // Keep Height.
			expand = TextureRect::EXPAND_FIT_HEIGHT_PROPORTIONAL;
		} break;
		case 4: { // Cover.
			stretch = TextureRect::STRETCH_KEEP_ASPECT_COVERED;
		} break;
		case 5: { // Ignore: scaled to the whole screen.
			stretch = TextureRect::STRETCH_SCALE;
		} break;
		default: { // Keep.
		} break;
	}
	p_logo->set_stretch_mode(stretch);
	p_logo->set_expand_mode(expand);
}

void TransitionScreen::set_default_boot_logo_png(const uint8_t *p_png, int p_size) {
	default_boot_logo_png = p_png;
	default_boot_logo_png_size = p_size;
}

Ref<PackedScene> TransitionScreen::create_template(Template p_template) {
	ERR_FAIL_INDEX_V(int(p_template), int(TEMPLATE_MAX), Ref<PackedScene>());
	const bool loading = p_template == TEMPLATE_LOADING;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	TransitionScreen *root = loading ? static_cast<TransitionScreen *>(memnew(LoadingScreen)) : static_cast<TransitionScreen *>(memnew(SplashScreen));
	root->set_name(loading ? "LoadingScreen" : "SplashScreen");
	root->set_animation_player(NodePath("AnimationPlayer"));
	root->set_intro_animation("intro");
	root->set_outro_animation("outro");

	ColorRect *background = memnew(ColorRect);
	background->set_name("Background");
	const Color background_color = settings->get_setting("application/boot_splash/bg_color", Color(0.141f, 0.141f, 0.141f));
	background->set_color(background_color);
	root->add_child(background);
	background->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	background->set_owner(root);

	if (!loading) {
		// Godot's own boot splash: the background color and the boot image, no text.
		Control *splash_content = memnew(Control);
		splash_content->set_name("Content");
		splash_content->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		root->add_child(splash_content);
		splash_content->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		splash_content->set_owner(root);

		const bool show_image = settings->get_setting("application/boot_splash/show_image", true);
		const Ref<Texture2D> splash_logo = show_image ? _get_splash_logo_texture() : Ref<Texture2D>();
		if (splash_logo.is_valid()) {
			TextureRect *logo = memnew(TextureRect);
			logo->set_name("Logo");
			logo->set_texture(splash_logo);
			logo->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
			_apply_boot_stretch_mode(logo, settings->get_setting("application/boot_splash/stretch_mode", 1));
			logo->set_texture_filter(bool(settings->get_setting("application/boot_splash/use_filter", true)) ? CanvasItem::TEXTURE_FILTER_LINEAR : CanvasItem::TEXTURE_FILTER_NEAREST);
			splash_content->add_child(logo);
			logo->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
			logo->set_owner(root);
		}
	}

	if (loading) {
		CenterContainer *content = memnew(CenterContainer);
		content->set_name("Content");
		content->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		root->add_child(content);
		content->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		content->set_owner(root);

		VBoxContainer *column = memnew(VBoxContainer);
		column->set_name("Column");
		column->set_alignment(BoxContainer::ALIGNMENT_CENTER);
		content->add_child(column);
		column->set_owner(root);

		column->add_theme_constant_override(SNAME("separation"), 20);
		const Color text_color = background_color.get_luminance() < 0.5f ? Color(0.9f, 0.9f, 0.9f) : Color(0.1f, 0.1f, 0.1f);

		// The logo of the project (when it has an image) above its name.
		const Ref<Texture2D> logo_texture = _get_logo_texture();
		if (logo_texture.is_valid()) {
			TextureRect *logo = memnew(TextureRect);
			logo->set_name("Logo");
			logo->set_texture(logo_texture);
			logo->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
			logo->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
			logo->set_custom_minimum_size(Size2(128, 128));
			column->add_child(logo);
			logo->set_owner(root);
		}
		Label *title = memnew(Label);
		title->set_name("Title");
		title->set_text(String(settings->get_setting("application/config/name", String())));
		title->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		_style_label(title, background_color, 28);
		column->add_child(title);
		title->set_owner(root);

		LoadingScreen *screen = static_cast<LoadingScreen *>(root);
		const PackedStringArray tips = { "Edit this scene to change the look of the loading screen.", "Set your own tips in the Tips property of the root node." };
		Label *tip = memnew(Label);
		tip->set_name("Tip");
		tip->set_text(tips[0]); // Preview in the editor; the screen shows the tips at runtime.
		tip->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		tip->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		tip->set_custom_minimum_size(Size2(480, 0));
		_style_label(tip, background_color, 18);
		column->add_child(tip);
		tip->set_owner(root);

		// A rounded bar: a faint track and a fill in the text color.
		ProgressBar *bar = memnew(ProgressBar);
		bar->set_name("ProgressBar");
		bar->set_custom_minimum_size(Size2(480, 12));
		bar->set_show_percentage(false);
		Ref<StyleBoxFlat> track;
		track.instantiate();
		track->set_bg_color(Color(text_color.r, text_color.g, text_color.b, 0.15f));
		track->set_corner_radius_all(6);
		Ref<StyleBoxFlat> fill;
		fill.instantiate();
		fill->set_bg_color(text_color);
		fill->set_corner_radius_all(6);
		bar->add_theme_style_override(SNAME("background"), track);
		bar->add_theme_style_override(SNAME("fill"), fill);
		column->add_child(bar);
		bar->set_owner(root);
		_add_observer(bar, root);

		Label *count = memnew(Label);
		count->set_name("Count");
		count->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		_style_label(count, background_color, 16);
		column->add_child(count);
		count->set_owner(root);
		_add_observer(count, root); // "{completed} / {total}", empty until the total is known.

		screen->set_tip_label(NodePath("Content/Column/Tip"));
		screen->set_tips(tips);
		screen->set_min_duration(0.5);
	}

	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("AnimationPlayer");
	root->add_child(player);
	player->set_owner(root);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("intro", _make_fade_animation(true, 0.6));
	library->add_animation("outro", _make_fade_animation(false, 0.6));
	player->add_animation_library(StringName(), library);

	Ref<PackedScene> scene;
	scene.instantiate();
	const Error err = scene->pack(root);
	memdelete(root);
	ERR_FAIL_COND_V(err != OK, Ref<PackedScene>());
	return scene;
}
