/**************************************************************************/
/*  node_records_dialog.h                                                 */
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
#include "core/io/property_selection.h"
#include "core/templates/local_vector.h"
#include "scene/gui/dialogs.h"
#include "scene/main/node_records.h"

class Button;
class CheckBox;
class EditorDataTableGrid;
class EditorFileDialog;
class Label;
class LineEdit;
class Node;
class OptionButton;
class Timer;
class Tree;
class TreeItem;

// "Create Node Records..." and "Apply Node Records..." of the Scene dock (#838). The dialog builds the PropertySelection
// of NodeRecords::collect() from the classes found under a node (`c:Class`, selection.classes) and the variables of a class
// (`p:name`, selection.properties). The selection is also a text that can be edited and copied; the first rows of
// collect() are the preview. "Open as Table" opens the whole result unsaved in the Data Tables dock. The last choice per
// scene and node is kept in the project's editor metadata. Apply reads a table file and writes its rows back as one undo
// action of the edited scene, from NodeRecords::plan_apply().
class NodeRecordsDialog : public ConfirmationDialog {
	GDCLASS(NodeRecordsDialog, ConfirmationDialog);

public:
	// One class of the tree: native classes up to Node, script classes (`class_name`) under their base.
	struct ClassEntry {
		StringName name;
		StringName parent; // Empty for Node.
		int count = 0; // The nodes of this class, derived classes included.
	};

	static constexpr int PREVIEW_ROWS = 10;

private:
	static constexpr const char *METADATA_SECTION = "node_records";

	ObjectID node_id;
	ObjectID apply_node_id;
	bool updating = false;
	LocalVector<ClassEntry> classes;
	// Cached per node set (rebuilt when an option changes), not per keystroke.
	LocalVector<Node *> nodes;
	Timer *filter_timer = nullptr;

	OptionButton *scope_button = nullptr;
	CheckBox *include_check = nullptr;
	Tree *class_tree = nullptr;
	Tree *property_tree = nullptr;
	Label *property_label = nullptr;
	LineEdit *filter_edit = nullptr;
	Button *copy_button = nullptr;
	EditorDataTableGrid *preview = nullptr;
	Label *preview_label = nullptr;
	EditorFileDialog *apply_dialog = nullptr;

	Node *_get_node() const;
	NodeRecords::Scope _get_scope() const;
	// The table of collect(); null without a record. `p_message` gets the reason of an error.
	Ref<DataTable> _create_table(String *r_message = nullptr) const;
	void _collect();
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
	void _options_changed();
	void _filter_changed(const String &);
	void _copy_filter();
	static String _filter_tooltip();
	void _confirmed();
	void _visibility_changed();
	void _apply_file_selected(const String &p_path);

protected:
	void _notification(int p_what);

public:
	// The nodes collect() reads for the scope, in its order.
	static void collect_nodes(Node *p_root, NodeRecords::Scope p_scope, LocalVector<Node *> &r_nodes);
	// The classes of the nodes in tree order (parents first, siblings sorted by name) with their counts.
	static void collect_classes(const LocalVector<Node *> &p_nodes, LocalVector<ClassEntry> &r_classes);
	// The entries of the filter text: split at commas, trimmed, empty ones dropped.
	static PackedStringArray parse_filter(const String &p_text);
	static String join_filter(const PackedStringArray &p_filter);
	// The filter with `p_entry` added at the end or removed (a `p:` prefix is the same as none).
	static PackedStringArray set_filter_entry(const PackedStringArray &p_filter, const String &p_entry, bool p_on);
	// `c:` entries become the classes, the others (with or without `p:`) the properties; null for an empty filter.
	static Ref<PropertySelection> make_selection(const PackedStringArray &p_filter);

	// The changes the rows of a table make on the nodes below `p_root` (NodeRecords::plan_apply()), without making them.
	// ERR_FILE_CANT_READ for a file that does not load; the message of a failed mapping goes to `r_message`.
	static Error plan_apply_table(Node *p_root, const Ref<DataTable> &p_table, Vector<NodeRecords::Change> &r_changes, String *r_message = nullptr);
	static Error plan_apply_file(Node *p_root, const String &p_path, Vector<NodeRecords::Change> &r_changes, String *r_message = nullptr);
	// Adds the changes to the open action of an EditorUndoRedoManager or an UndoRedo; commit it with execute.
	template <typename T>
	static void add_apply_changes(const Vector<NodeRecords::Change> &p_changes, T *p_undo_redo) {
		for (const NodeRecords::Change &change : p_changes) {
			Object *holder = ObjectDB::get_instance(change.object);
			ERR_CONTINUE(holder == nullptr);
			p_undo_redo->add_do_property(holder, change.property, change.new_value);
			p_undo_redo->add_undo_property(holder, change.property, change.old_value);
		}
	}

	void popup_create(Node *p_node);
	void popup_apply(Node *p_node);

	NodeRecordsDialog();
};
