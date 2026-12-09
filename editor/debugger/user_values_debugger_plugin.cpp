/**************************************************************************/
/*  user_values_debugger_plugin.cpp                                       */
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

#include "user_values_debugger_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/tree.h"
#include "servers/user_values/user_values_server.h"

void UserValuesDebuggerPlugin::setup_session(int p_session) {
	Ref<EditorDebuggerSession> session = get_session(p_session);
	ERR_FAIL_COND(session.is_null());
	Tree *tree = memnew(Tree);
	tree->set_name(TTRC("User Values"));
	tree->set_columns(3);
	tree->set_column_titles_visible(true);
	tree->set_column_title(0, TTRC("Key"));
	tree->set_column_title(1, TTRC("Type"));
	tree->set_column_title(2, TTRC("Value"));
	tree->set_column_expand(1, false);
	tree->set_column_custom_minimum_width(1, 100 * EDSCALE);
	tree->set_hide_root(true);
	tree->set_select_mode(Tree::SELECT_ROW);
	session->connect(SNAME("started"), callable_mp(tree, &Tree::clear));
	session->add_session_tab(tree);
	trees[p_session] = tree->get_instance_id();
}

bool UserValuesDebuggerPlugin::capture(const String &p_message, const Array &p_data, int p_session) {
	if (p_message != UserValuesServer::DEBUGGER_MESSAGE_VALUES) {
		return false;
	}
	ERR_FAIL_COND_V(p_data.size() != 1 || p_data[0].get_type() != Variant::DICTIONARY, true);
	const ObjectID *tree_id = trees.getptr(p_session);
	ERR_FAIL_NULL_V(tree_id, true);
	Tree *tree = ObjectDB::get_instance<Tree>(*tree_id);
	if (tree) {
		_update_tree(tree, p_data[0]);
	}
	return true;
}

bool UserValuesDebuggerPlugin::has_capture(const String &p_capture) const {
	return p_capture == UserValuesServer::DEBUGGER_CAPTURE;
}

void UserValuesDebuggerPlugin::_update_tree(Tree *p_tree, const Dictionary &p_values) {
	p_tree->clear();
	TreeItem *root = p_tree->create_item();
	for (const KeyValue<Variant, Variant> &kv : p_values) {
		TreeItem *item = p_tree->create_item(root);
		const String key = kv.key;
		const String type_name = Variant::get_type_name(kv.value.get_type());
		const String value_text = kv.value.get_construct_string();
		item->set_text(0, key);
		item->set_text(1, type_name);
		item->set_text(2, value_text);
		item->set_tooltip_text(2, value_text);
	}
}
