/**************************************************************************/
/*  environment_transition_area_2d.h                                      */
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

#ifndef _3D_DISABLED // Without 3D there is no WorldEnvironment.

#include "scene/2d/physics/area_2d.h"
#include "scene/3d/environment_transition_area_internal.h"

class EnvironmentTransitionArea2D : public Area2D {
	GDCLASS(EnvironmentTransitionArea2D, Area2D);

	EnvironmentTransitionAreaInternal internal{ this };

	static bool _is_counted(Node *p_body);
	void _body_entered(Node *p_body);
	void _body_exited(Node *p_body);
#ifdef TOOLS_ENABLED
	void _node_warning_changed(Node *p_node);
#endif // TOOLS_ENABLED

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_enter_environment(const Ref<Environment> &p_environment);
	Ref<Environment> get_enter_environment() const;

	void set_enter_transition(const Ref<EnvironmentTransition> &p_transition);
	Ref<EnvironmentTransition> get_enter_transition() const;

	void set_exit_environment(const Ref<Environment> &p_environment);
	Ref<Environment> get_exit_environment() const;

	void set_exit_transition(const Ref<EnvironmentTransition> &p_transition);
	Ref<EnvironmentTransition> get_exit_transition() const;

	void set_required_bodies(int p_count);
	int get_required_bodies() const;

	PackedStringArray get_configuration_warnings() const override;

	EnvironmentTransitionArea2D();
};

#endif // _3D_DISABLED
