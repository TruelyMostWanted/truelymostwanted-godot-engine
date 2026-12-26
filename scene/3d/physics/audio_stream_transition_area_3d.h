/**************************************************************************/
/*  audio_stream_transition_area_3d.h                                     */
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

#include "scene/3d/physics/area_3d.h"
#include "scene/audio/audio_stream_transition_area_internal.h"
#include "scene/property_list_helper.h"

class AudioStreamTransitionArea3D : public Area3D {
	GDCLASS(AudioStreamTransitionArea3D, Area3D);

public:
	enum Action {
		ACTION_CHANGE_STREAM = AudioStreamTransitionAreaInternal::ACTION_CHANGE_STREAM,
		ACTION_FADE_OUT = AudioStreamTransitionAreaInternal::ACTION_FADE_OUT,
		ACTION_RUN_COMMAND = AudioStreamTransitionAreaInternal::ACTION_RUN_COMMAND,
	};

private:
	static inline PropertyListHelper row_documentation[AudioStreamTransitionAreaInternal::EVENT_MAX];

	AudioStreamTransitionAreaInternal *internal = nullptr;

	static bool _is_counted(Node *p_body);
	void _body_entered(Node *p_body);
	void _body_exited(Node *p_body);

#ifdef TOOLS_ENABLED
	void _node_warning_changed(Node *p_node);
	void _node_added_or_removed(Node *p_node);
	void _swap_enter_changes(int p_a, int p_b);
	void _swap_exit_changes(int p_a, int p_b);
#endif // TOOLS_ENABLED

protected:
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_enter_change_count(int p_count);
	int get_enter_change_count() const;
	void set_enter_change(const NodePath &p_player, const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition = Ref<AudioStreamTransition>());
	void set_enter_fade_out(const NodePath &p_player, const Ref<AudioStreamTransition> &p_transition = Ref<AudioStreamTransition>());
	void set_enter_command(const NodePath &p_player, const Ref<AudioCommand> &p_command);
	void remove_enter_change(const NodePath &p_player);
	Ref<AudioStream> get_enter_change_stream(const NodePath &p_player) const;

	void set_exit_change_count(int p_count);
	int get_exit_change_count() const;
	void set_exit_change(const NodePath &p_player, const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition = Ref<AudioStreamTransition>());
	void set_exit_fade_out(const NodePath &p_player, const Ref<AudioStreamTransition> &p_transition = Ref<AudioStreamTransition>());
	void set_exit_command(const NodePath &p_player, const Ref<AudioCommand> &p_command);
	void remove_exit_change(const NodePath &p_player);
	Ref<AudioStream> get_exit_change_stream(const NodePath &p_player) const;

	void set_required_bodies(int p_count);
	int get_required_bodies() const;

	PackedStringArray get_configuration_warnings() const override;

	AudioStreamTransitionArea3D();
	~AudioStreamTransitionArea3D();
};

VARIANT_ENUM_CAST(AudioStreamTransitionArea3D::Action);
