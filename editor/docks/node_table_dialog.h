/**************************************************************************/
/*  node_table_dialog.h                                                   */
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

#include "core/io/data_table.h"
#include "core/templates/local_vector.h"
#include "scene/gui/dialogs.h"

class Button;
class CheckBox;
class EditorDataTableGrid;
class EditorFileDialog;
class Label;
class LineEdit;
class MenuButton;
class Node;
class OptionButton;
class Tree;
class TreeItem;

// "Create Node Table..." and "Apply Node Table..." of the Scene dock (#615). The dialog builds the property filter of
// DataTable::create_from_nodes() (#614) from the classes found under a node (`c:`), the properties of a class (`p:`)
// and Variant types (`t:`). The filter is also a text (the code format of #611) that can be edited and copied; the
// first rows of the result are the preview. "Open in Data Table Dock" opens the whole table unsaved. The last choice
// per scene and node is kept in the project's editor metadata. Apply reads a table file and writes it back as one
// undo action of the edited scene.
class NodeTableDialog : public ConfirmationDialog {
	GDCLASS(NodeTableDialog, ConfirmationDialog);

public:
	// One class of the tree: native classes up to Node, script classes (`class_name`) under their base.
	struct ClassEntry {
		StringName name;
		StringName parent; // Empty for Node.
		int count = 0; // The nodes of this class, derived classes included.
	};

	static constexpr int PREVIEW_ROWS = 10;

private:
	static constexpr const char *METADATA_SECTION = "node_table";

	ObjectID node_id;
	ObjectID apply_node_id;
	bool updating = false;
	LocalVector<ClassEntry> classes;

	OptionButton *mode_button = nullptr;
	CheckBox *include_check = nullptr;
	CheckBox *relative_check = nullptr;
	Tree *class_tree = nullptr;
	Tree *property_tree = nullptr;
	Label *property_label = nullptr;
	MenuButton *type_button = nullptr;
	LineEdit *filter_edit = nullptr;
	Button *copy_button = nullptr;
	EditorDataTableGrid *preview = nullptr;
	Label *preview_label = nullptr;
	EditorFileDialog *apply_dialog = nullptr;

	Node *_get_node() const;
	int _get_table_mode() const;
	Ref<DataTable> _create_table() const;
	String _get_metadata_key(const Node *p_node) const;
	void _save_choice() const;
	void _load_choice(const Node *p_node);
	void _rebuild_classes();
	void _rebuild_properties();
	void _update_checks();
	void _update_preview();
	void _set_entry(const String &p_entry, bool p_on);
	void _class_selected();
	void _class_edited();
	void _property_edited();
	void _type_menu_pressed(int p_id);
	void _options_changed();
	void _filter_changed(const String &p_text);
	void _copy_filter();
	void _confirmed();
	void _apply_file_selected(const String &p_path);

protected:
	void _notification(int p_what);

public:
	// The nodes a table of the root holds, in the order of create_from_nodes().
	static void collect_nodes(Node *p_root, bool p_descendants, bool p_include_root, LocalVector<Node *> &r_nodes);
	// The classes of the nodes in tree order (parents first, siblings sorted by name) with their counts.
	static void collect_classes(const LocalVector<Node *> &p_nodes, LocalVector<ClassEntry> &r_classes);
	// The entries of the filter text: split at commas, trimmed, empty ones dropped.
	static PackedStringArray parse_filter(const String &p_text);
	static String join_filter(const PackedStringArray &p_filter);
	// The filter with `p_entry` added at the end or removed (a `p:` prefix is the same as none).
	static PackedStringArray set_filter_entry(const PackedStringArray &p_filter, const String &p_entry, bool p_on);

	void popup_create(Node *p_node);
	void popup_apply(Node *p_node);

	NodeTableDialog();
};
