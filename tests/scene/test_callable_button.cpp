/**************************************************************************/
/*  test_callable_button.cpp                                              */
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

TEST_FORCE_LINK(test_callable_button)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "scene/gui/callable_button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestCallableButton {

static int bought = 0;
static Object *last_source = nullptr;

static void _on_buy(int p_item, Object *p_source) {
	bought += p_item;
	last_source = p_source;
}

static Ref<NamedCalls> _make_calls(const StringName &p_name) {
	Ref<NamedCall> call;
	call.instantiate();
	call->set_call_name(p_name);
	Ref<NamedCalls> calls;
	calls.instantiate();
	TypedArray<NamedCall> list;
	list.push_back(call);
	calls->set_calls(list);
	return calls;
}

TEST_CASE("[SceneTree][CallableButton] Pressing runs the calls, not in the editor") {
	CallableServer *server = CallableServer::get_singleton();
	server->register_callable("test/buy", callable_mp_static(&_on_buy));
	bought = 0;
	last_source = nullptr;

	Ref<NamedCalls> calls = _make_calls("test/buy");
	Ref<NamedCall> call = calls->get_calls()[0];
	Array args;
	args.push_back(2);
	call->set_arguments(args);
	call->set_append_source(true);

	CallableButton *button = memnew(CallableButton);
	SceneTree::get_singleton()->get_root()->add_child(button);
	button->set_calls(calls);
	button->press();
	CHECK(bought == 2);
	CHECK(last_source == button);

#ifdef TOOLS_ENABLED
	// An export template has no editor hint to set.
	Engine::get_singleton()->set_editor_hint(true);
	button->press();
	Engine::get_singleton()->set_editor_hint(false);
	CHECK(bought == 2);
#endif // TOOLS_ENABLED

	button->set_disabled(true);
	button->press();
	CHECK(bought == 2);

	memdelete(button);
	CHECK(server->unregister_callable("test/buy", callable_mp_static(&_on_buy)));
}

TEST_CASE("[SceneTree][CallableButton] Configuration warnings") {
	CallableButton *button = memnew(CallableButton);
	CHECK(button->get_configuration_warnings().size() == 1); // No calls.

	Ref<NamedCalls> calls = _make_calls(StringName());
	Ref<NamedCall> call = calls->get_calls()[0];
	button->set_calls(calls);
	CHECK(button->get_configuration_warnings().size() == 1); // Empty name.

	call->set_call_name("shop/buy");
	CHECK(button->get_configuration_warnings().is_empty()); // No declared names: no warning.

	ProjectSettings *project = ProjectSettings::get_singleton();
	const Variant old_names = project->get_setting(CallableServer::SETTING_NAMES);
	PackedStringArray declared;
	declared.push_back("shop/sell");
	project->set_setting(CallableServer::SETTING_NAMES, declared);
	CHECK(button->get_configuration_warnings().size() == 1); // Undeclared name.
	declared.push_back("shop/buy");
	project->set_setting(CallableServer::SETTING_NAMES, declared);
	CHECK(button->get_configuration_warnings().is_empty());
	project->set_setting(CallableServer::SETTING_NAMES, old_names);

	memdelete(button);
}

TEST_CASE("[SceneTree][CallableButton] CallablePad REQ-19: Runs its calls when it goes off too, warns for each call") {
	CallableServer *server = CallableServer::get_singleton();
	server->register_callable("test/buy", callable_mp_static(&_on_buy));
	bought = 0;

	Ref<NamedCalls> calls = _make_calls("test/buy");
	Ref<NamedCall> call = calls->get_calls()[0];
	Array args;
	args.push_back(1);
	call->set_arguments(args);
	call->set_append_source(true);
	CallableButton *button = memnew(CallableButton);
	button->set_toggle_mode(true);
	button->set_calls(calls);
	button->press(); // Also outside of the tree.
	CHECK(bought == 1);
	button->press();
	CHECK(bought == 2);
	button->set_pressed(true);
	CHECK(bought == 2);

	TypedArray<NamedCall> unnamed;
	unnamed.push_back(_make_calls(StringName())->get_calls()[0]);
	unnamed.push_back(_make_calls(StringName())->get_calls()[0]);
	calls->set_calls(unnamed);
	CHECK(button->get_configuration_warnings().size() == 2);

	memdelete(button);
	CHECK(server->unregister_callable("test/buy", callable_mp_static(&_on_buy)));
}

} // namespace TestCallableButton
