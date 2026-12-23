/**************************************************************************/
/*  color_token_server.h                                                  */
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

#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "servers/color_tokens/color_tokens.h"

// Knows which look counts now and gives the color of a name (#938). A color is new at once, listeners and the signal
// follow in flush(), once per frame. Main thread only.
class ColorTokenServer : public Object {
	GDCLASS(ColorTokenServer, Object);

public:
	enum Mode {
		MODE_SYSTEM,
		MODE_LIGHT,
		MODE_DARK,
		MODE_MAX,
	};

	static constexpr const char *SETTING_TOKENS = "gui/colors/tokens";
	static constexpr const char *SETTING_DEFAULT_MODE = "gui/colors/default_mode";

private:
	static ColorTokenServer *singleton;

	Ref<ColorTokens> tokens;
	HashMap<StringName, Color> current_colors; // In the order of get_token_names().
	HashMap<StringName, Color> previous_colors; // Before the first change of this frame.
	mutable HashSet<StringName> unknown_names; // Already warned about.
	HashMap<StringName, Color> shader_parameters; // The global shader parameters of this server, with the prefix.
	HashSet<StringName> shader_conflicts; // Parameters of the project with such a name, already reported.
	LocalVector<Callable> listeners;
	Mode mode = MODE_SYSTEM;
	int preview = -1; // ColorTokens::Appearance, or -1 for the look of the game.
	ColorTokens::Appearance appearance = ColorTokens::APPEARANCE_DARK;
	bool change_queued = false;
	bool shader_parameters_queued = false;
	uint64_t flush_count = 0;
	bool window_focused = true;

	ColorTokens::Appearance _find_appearance() const;
	void _load_project_tokens();
	static bool _has_same_colors(const HashMap<StringName, Color> &p_a, const HashMap<StringName, Color> &p_b);

protected:
	static void _bind_methods();

public:
	static ColorTokenServer *get_singleton() { return singleton; }

	void set_mode(Mode p_value);
	Mode get_mode() const { return mode; }
	void set_tokens(const Ref<ColorTokens> &p_value);
	Ref<ColorTokens> get_tokens() const { return tokens; }

	ColorTokens::Appearance get_appearance() const { return appearance; }
	Color get_color(const StringName &p_token, const Color &p_default = Color(1, 0, 1, 1)) const;
	PackedStringArray get_token_names() const;
	bool is_dark() const;

	// C++ only. Shows one look (ColorTokens::Appearance) in the open scenes of the editor, whatever the mode and the
	// accessibility settings say. -1: the look of the game again. Never saved.
	void set_preview(int p_appearance);
	int get_preview() const { return preview; }

	// C++ only. Asks for the look again and collects its colors. Queues a change if one is different.
	void update_colors();

	// C++ only. Called without arguments before `tokens_changed`, in the order in which they were added.
	void add_listener(const Callable &p_callback);
	void remove_listener(const Callable &p_callback);
	uint32_t get_listener_count() const { return listeners.size(); }

	// C++ only. How often flush() called the listeners, so that one can see that it has the new colors already.
	uint64_t get_flush_count() const { return flush_count; }

	// C++ only. True for "token_ink" if this server made that global shader parameter, false for one of the project.
	bool has_shader_parameter(const StringName &p_parameter) const { return shader_parameters.has(p_parameter); }

	// Engine hooks, not bound. start(): Main::setup2() reads the project settings and follows the system, before the
	// settings of the player are applied.
	void start();
	// Adds, sets and removes the global shader parameters, so that they are the names of now.
	void update_shader_parameters();
	// Main::iteration(), before drawing: tells the game about a change. Returns true if a color is different.
	bool flush();

	ColorTokenServer();
	~ColorTokenServer();
};

VARIANT_ENUM_CAST(ColorTokenServer::Mode);
