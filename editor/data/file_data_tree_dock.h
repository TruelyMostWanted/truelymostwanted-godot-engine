/**************************************************************************/
/*  file_data_tree_dock.h                                                 */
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

#include "core/io/data_layout.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/file_data_tree_model.h"
#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"

class Button;
class ConfirmationDialog;
class EditorFileDialog;
class FileDataModeSwitch;
class FileDataNameList;
class Label;
class LineEdit;
class MenuButton;
class OptionButton;
class PanelContainer;
class PopupMenu;
class Tree;
class TreeItem;
class VBoxContainer;

// The Tree dock (#875, mock-ups `tree-dock-view.png` and `tree-dock-edit.png`): the nested structure of JSON, INI, XML, YAML
// and TOML files. Left, Files above Nodes, each with a filter; right, the mode switch and the toolbar, the path of the node
// and the table of its attributes (Name, Type, Value). The dock works on the EditorDataDocument of each file: View Mode shows
// what the Script tab has typed and is read-only; in Edit Mode every edit is one step of the document (`commit_text()`), the
// Script tab follows and Ctrl+Z undoes it. The tree and its edits are the format of the file (EditorDataFormat); what is a node and
// what an attribute is FileDataTreeModel. The look comes from the editor theme (DataFileStyles, type "FileData").
// Opens when a file it takes is selected; double-clicking a list of records shows it in the Tables dock.
class FileDataTreeDock : public EditorDock {
	GDCLASS(FileDataTreeDock, EditorDock);

	enum NodeAction {
		NODE_ADD,
		NODE_DUPLICATE,
		NODE_RENAME,
		NODE_DELETE,
		NODE_MOVE_UP,
		NODE_MOVE_DOWN,
		NODE_COPY_PATH,
	};

	enum AttributeAction {
		ATTRIBUTE_ADD,
		ATTRIBUTE_RENAME,
		ATTRIBUTE_DELETE,
		ATTRIBUTE_COPY_PATH,
		ATTRIBUTE_COPY_VALUE,
		ATTRIBUTE_TYPE_BASE, // The type items follow: ATTRIBUTE_TYPE_BASE + Variant::Type.
	};

	enum NameDialogAction {
		NAME_ADD_NODE,
		NAME_RENAME_NODE,
		NAME_ADD_ATTRIBUTE,
		NAME_RENAME_ATTRIBUTE,
	};

	struct OpenFile {
		Ref<Resource> resource;
		String listed_path; // The FileSystem dock takes the path of a deleted resource before it says so.
		Ref<EditorDataDocument> document;
		Ref<EditorDataFormat> format;
		FileDataTreeModel model; // The tree of the text of the document, read again when the text changes.
		bool synced = false;
		String notice; // Set when an edit could not keep the comments and the spelling of the text.
		PackedStringArray node; // The selected node.
		HashSet<String> expanded; // join_path() of the expanded nodes.
		HashMap<String, Ref<DataLayout>> layouts; // join_path() of a node -> its DataLayout (#876 L1), remembered per file (#824).
	};

	static inline FileDataTreeDock *singleton = nullptr;

	LocalVector<OpenFile> open_files;
	int current = -1;
	bool update_queued = false;
	bool update_hidden = false; // Something changed while another dock was shown: _update() runs when this one is.
	bool updating = false; // The lists are built: their signals are no user actions.
	HashMap<String, TreeItem *> node_items; // join_path() -> item of the Nodes tree.
	String message; // The last result of an action, shown in the status line.
	int search_index = -1;
	String search_attribute; // The attribute the last search match selects.
	NameDialogAction name_action = NAME_ADD_NODE;
	String name_target; // The segment of the node or attribute the name dialog works on.
	String file_menu_file; // The path of the file of the file menu.

	// Left.
	PanelContainer *left_panel = nullptr;
	PanelContainer *files_head = nullptr;
	Label *files_head_label = nullptr;
	LineEdit *files_filter = nullptr;
	FileDataNameList *files_tree = nullptr;
	PanelContainer *nodes_head = nullptr;
	Label *nodes_head_label = nullptr;
	Button *node_add_button = nullptr;
	Button *node_duplicate_button = nullptr;
	Button *node_rename_button = nullptr;
	Button *node_delete_button = nullptr;
	Button *node_up_button = nullptr;
	Button *node_down_button = nullptr;
	LineEdit *nodes_filter = nullptr;
	Tree *nodes_tree = nullptr;

	// Right.
	PanelContainer *right_panel = nullptr;
	VBoxContainer *content_box = nullptr;
	PanelContainer *toolbar = nullptr;
	FileDataModeSwitch *mode_switch = nullptr;
	Button *attribute_add_button = nullptr;
	Button *attribute_rename_button = nullptr;
	Button *attribute_delete_button = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	MenuButton *layout_button = nullptr;
	EditorFileDialog *layout_dialog = nullptr;
	LineEdit *search_edit = nullptr;
	PanelContainer *path_bar = nullptr;
	Label *path_label = nullptr;
	PanelContainer *notice_bar = nullptr;
	Label *notice_label = nullptr;
	Tree *attribute_tree = nullptr;
	PanelContainer *status_bar = nullptr;
	Label *status_label = nullptr;
	Label *lock_label = nullptr;
	VBoxContainer *empty_box = nullptr;
	Label *empty_label = nullptr;

	PopupMenu *file_menu = nullptr;
	PopupMenu *node_menu = nullptr;
	PopupMenu *attribute_menu = nullptr;
	PopupMenu *type_menu = nullptr;
	ConfirmationDialog *name_dialog = nullptr;
	ConfirmationDialog *delete_dialog = nullptr;
	ConfirmationDialog *comment_dialog = nullptr;
	LineEdit *name_edit = nullptr;
	OptionButton *name_type = nullptr; // The kind of a new node, the type of a new attribute.
	Label *name_message = nullptr;

	OpenFile *_get_file();
	const OpenFile *_get_file() const;
	static String _get_listed_path(const OpenFile &p_file); // Also after the resource lost its path.
	bool _is_editing() const;
	String _get_error(const OpenFile &p_file) const;
	PackedStringArray _get_default_node(const OpenFile &p_file) const;
	Color _get_color(const StringName &p_name) const;
	Color _get_kind_color(const String &p_path) const;

	void _select_file(int p_index);
	void _close_file(int p_index);
	void _file_selected();
	void _file_mouse_selected(const Vector2 &p_position, int p_button);
	void _file_menu_pressed(int p_id);
	void _filter_changed(const String &p_text) { _queue_update(); }

	void _update_files();
	void _build_nodes(OpenFile &p_file);
	void _build_children(OpenFile &p_file, TreeItem *p_parent, const PackedStringArray &p_path, const String &p_filter);
	bool _subtree_matches(const OpenFile &p_file, const PackedStringArray &p_path, const FileDataTreeModel::Entry &p_entry, const String &p_filter) const;
	void _fill_item(OpenFile &p_file, TreeItem *p_item);
	void _fill_expanded(const String &p_path);
	void _node_collapsed(TreeItem *p_item);
	void _node_selected();
	void _node_activated();
	void _node_mouse_selected(const Vector2 &p_position, int p_button);
	void _select_node(OpenFile &p_file, const PackedStringArray &p_path);
	void _update_attributes();
	void _attribute_edited();
	void _attribute_activated();
	void _attribute_mouse_selected(const Vector2 &p_position, int p_button);
	void _update_state();
	void _update_status();
	void _update();
	void _queue_update();

	void _search_changed(const String &p_text);
	void _search_submitted(const String &p_text);

	// Edits: each one is one step of the document.
	// Reads the tree again when the text of the document changed.
	void _sync(OpenFile &p_file);
	// Asks before the comments of the file are lost; false if there are none to lose (or the loss was accepted).
	bool _ask_comment_loss(bool p_value_edit = false);
	// Applies the edits of the format one after the other to the text of the document and commits the result as one step.
	// p_value_edit: a value edit, which asks about comments only when the format had to write the text again (#824).
	bool _run_edits(const String &p_name, const Vector<Dictionary> &p_edits, bool p_value_edit = false);
	void _node_action(int p_action);
	void _delete_node();
	void _comment_loss_accepted();
	void _attribute_action(int p_action);
	void _type_chosen(int p_id);
	void _name_dialog_requested(NameDialogAction p_action, const String &p_target, const String &p_text);
	void _name_text_changed(const String &p_text);
	void _name_confirmed();
	void _set_attribute_type(const String &p_segment, Variant::Type p_type);
	void _undo();
	void _redo();
	void _toggle_bool(const String &p_segment);
	void _show_message(const String &p_message);

	String _get_selected_attribute() const;
	int _get_sibling_target(const OpenFile &p_file, bool p_up) const;
	void _apply_style();
	void _document_changed();
	// The DataLayout of the node at p_path: its own, else the one of the list it is an entry of.
	Ref<DataLayout> _get_layout(const OpenFile &p_file, const PackedStringArray &p_path) const;
	void _store_layouts(const OpenFile &p_file); // Into the file memory of the editor (`.godot/`).
	void _layout_menu_id_pressed(int p_id);
	void _layout_file_selected(const String &p_path);
	void _commit_cell_edit();
	void _resource_changed() { _queue_update(); }

protected:
	void _notification(int p_what);
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;

public:
	static FileDataTreeDock *get_singleton() { return singleton; }
	// A resource the dock opens on selection: FileDataTreeModel::is_tree_file(), and not a file the Tables dock takes.
	static bool can_open_automatically(const Object *p_object);
	// Opens the file in the Files list, or selects it there. With `p_node` (join_path()) the node is selected.
	void edit(const Ref<Resource> &p_resource, const String &p_node = String());
	// Signals of the FileSystem dock. A moved file comes here before or after its resource gets the new path.
	void resource_removed(const Ref<Resource> &p_resource); // Comes first, while the resource still has its path.
	void file_removed(const String &p_file);
	void folder_removed(const String &p_folder);
	void file_moved(const String &p_old_file, const String &p_new_file);
	int get_open_file_count() const { return open_files.size(); }

	FileDataTreeDock();
	~FileDataTreeDock();
};

class FileDataTreeDockPlugin : public EditorPlugin {
	GDCLASS(FileDataTreeDockPlugin, EditorPlugin);

	FileDataTreeDock *dock = nullptr;

public:
	virtual String get_plugin_name() const override { return "FileDataTree"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual bool can_auto_hide() const override { return false; }
	virtual void make_visible(bool p_visible) override;

	FileDataTreeDockPlugin();
};
