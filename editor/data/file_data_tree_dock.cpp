/**************************************************************************/
/*  file_data_tree_dock.cpp                                               */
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

#include "file_data_tree_dock.h"

#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/text_file.h"
#include "core/object/callable_mp.h"
#include "editor/data/data_transfer_request.h"
#include "editor/data/data_transfer_style.h"
#include "editor/data/file_data_mode_switch.h"
#include "editor/data/file_data_name_list.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/data/file_data_tree_model.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/scene_string_names.h"
#include "servers/display/display_server.h"

static String _file_path_of(const Ref<Resource> &p_resource) {
	return EditorDataDocument::get_path_of(p_resource.ptr());
}

static PackedStringArray _slice_path(const PackedStringArray &p_path, int p_size) {
	return p_path.slice(0, p_size);
}

static Variant _default_value(Variant::Type p_type) {
	switch (p_type) {
		case Variant::INT:
			return int64_t(0);
		case Variant::FLOAT:
			return 0.0;
		case Variant::BOOL:
			return false;
		case Variant::ARRAY:
			return Array();
		case Variant::NIL:
			return Variant();
		default:
			return String();
	}
}

static Button *_make_button(const String &p_text, const String &p_tooltip = String()) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_tooltip_text(p_tooltip);
	button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	return button;
}

static LineEdit *_make_filter(VBoxContainer *p_parent) {
	MarginContainer *margin = memnew(MarginContainer);
	margin->set_theme_type_variation(SNAME("FileDataFilterMargin"));
	p_parent->add_child(margin);
	LineEdit *filter = memnew(LineEdit);
	filter->set_placeholder(TTR("Filter"));
	filter->set_clear_button_enabled(false);
	margin->add_child(filter);
	return filter;
}

FileDataTreeDock::OpenFile *FileDataTreeDock::_get_file() {
	return current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
}

const FileDataTreeDock::OpenFile *FileDataTreeDock::_get_file() const {
	return current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
}

String FileDataTreeDock::_get_listed_path(const OpenFile &p_file) {
	const String path = p_file.resource->get_path();
	return path.is_empty() ? p_file.listed_path : path;
}

bool FileDataTreeDock::_is_editing() const {
	const OpenFile *file = _get_file();
	return file && file->document.is_valid() && file->document->get_mode() == EditorDataDocument::MODE_EDIT && _get_error(*file).is_empty();
}

String FileDataTreeDock::_get_error(const OpenFile &p_file) const {
	if (p_file.document.is_valid() && p_file.document->has_error()) {
		return p_file.document->can_edit();
	}
	return p_file.model.is_valid() ? String() : TTR("The text cannot be read as a tree of this file type.");
}

PackedStringArray FileDataTreeDock::_get_default_node(const OpenFile &p_file) const {
	Vector<FileDataTreeModel::Attribute> attributes;
	p_file.model.get_attributes(PackedStringArray(), attributes);
	if (!attributes.is_empty()) {
		return PackedStringArray();
	}
	LocalVector<FileDataTreeModel::Entry> nodes;
	p_file.model.get_nodes(PackedStringArray(), nodes);
	PackedStringArray path;
	if (!nodes.is_empty()) {
		path.push_back(nodes[0].segment);
	}
	return path;
}

Color FileDataTreeDock::_get_color(const StringName &p_name) const {
	return get_theme_color(p_name, SNAME("FileData"));
}

Color FileDataTreeDock::_get_kind_color(const String &p_path) const {
	const String extension = p_path.get_extension().to_lower();
	if (extension == "ini" || extension == "cfg") {
		return _get_color(SNAME("kind_ini"));
	} else if (extension == "json") {
		return _get_color(SNAME("kind_json"));
	} else if (extension == "xml") {
		return _get_color(SNAME("kind_xml"));
	} else if (extension == "toml") {
		return _get_color(SNAME("kind_toml"));
	} else if (extension == "toon") {
		return _get_color(SNAME("kind_toon"));
	} else if (extension == "ron") {
		return _get_color(SNAME("kind_ron"));
	} else if (extension == "yaml" || extension == "yml") {
		return _get_color(SNAME("kind_yaml"));
	}
	return _get_color(SNAME("text_dim"));
}

// Files

void FileDataTreeDock::_select_file(int p_index) {
	if (p_index == current) {
		return;
	}
	current = p_index;
	search_index = -1;
	message = String();
	_queue_update();
}

void FileDataTreeDock::_close_file(int p_index) {
	ERR_FAIL_INDEX(p_index, (int)open_files.size());
	OpenFile &file = open_files[p_index];
	file.resource->disconnect_changed(callable_mp(this, &FileDataTreeDock::_resource_changed));
	if (file.document.is_valid()) {
		file.document->disconnect(SNAME("mode_changed"), callable_mp(this, &FileDataTreeDock::_document_changed).unbind(1));
		file.document->disconnect(SNAME("text_changed"), callable_mp(this, &FileDataTreeDock::_document_changed));
		file.document->disconnect(SNAME("unsaved_changed"), callable_mp(this, &FileDataTreeDock::_document_changed));
		file.document->disconnect(SNAME("flush_requested"), callable_mp(this, &FileDataTreeDock::_commit_cell_edit));
	}
	open_files.remove_at(p_index);
	if (open_files.is_empty()) {
		current = -1;
	} else if (current > p_index) {
		current--;
	} else if (current >= (int)open_files.size()) {
		current = open_files.size() - 1;
	}
	_queue_update();
}

void FileDataTreeDock::_file_selected() {
	if (updating) {
		return;
	}
	TreeItem *item = files_tree->get_selected();
	if (item) {
		_select_file(item->get_metadata(0));
	}
}

void FileDataTreeDock::_file_mouse_selected(const Vector2 &p_position, int p_button) {
	if (MouseButton(p_button) != MouseButton::RIGHT || updating) {
		return;
	}
	TreeItem *item = files_tree->get_selected();
	if (!item) {
		return;
	}
	file_menu_file = String(item->get_metadata(0));
	file_menu->clear();
	file_menu->add_item(TTR("Close"), 0);
	file_menu->set_position(files_tree->get_screen_position() + p_position);
	file_menu->reset_size();
	file_menu->popup();
}

void FileDataTreeDock::_file_menu_pressed(int p_id) {
	const int index = file_menu_file.to_int();
	if (p_id == 0 && index >= 0 && index < (int)open_files.size()) {
		_close_file(index);
	}
}

void FileDataTreeDock::_update_files() {
	files_tree->clear();
	files_tree->create_item();
	const String filter = files_filter->get_text().to_lower();
	const Ref<Texture2D> icon = get_editor_theme_icon(SNAME("FileDataKind"));
	for (int i = 0; i < (int)open_files.size(); i++) {
		const String path = _file_path_of(open_files[i].resource);
		if (!filter.is_empty() && !path.get_file().to_lower().contains(filter)) {
			continue;
		}
		const Ref<EditorDataDocument> &document = open_files[i].document;
		TreeItem *item = files_tree->add_row(FileDataNameList::get_file_text(path, document.is_valid() && document->is_unsaved()), path.get_base_dir());
		item->set_metadata(0, i);
		item->set_icon(0, icon);
		item->set_icon_modulate(0, _get_kind_color(path));
		item->set_tooltip_text(0, path);
		item->set_custom_color(1, _get_color(SNAME("text_dim")));
		item->set_tooltip_text(1, path);
		if (i == current) {
			item->select(0);
		}
	}
}

// Nodes

bool FileDataTreeDock::_subtree_matches(const OpenFile &p_file, const PackedStringArray &p_path, const FileDataTreeModel::Entry &p_entry, const String &p_filter) const {
	if (p_entry.key.to_lower().contains(p_filter)) {
		return true;
	}
	PackedStringArray path = p_path;
	path.push_back(p_entry.segment);
	LocalVector<FileDataTreeModel::Entry> nodes;
	p_file.model.get_nodes(path, nodes);
	for (const FileDataTreeModel::Entry &node : nodes) {
		if (_subtree_matches(p_file, path, node, p_filter)) {
			return true;
		}
	}
	return false;
}

void FileDataTreeDock::_build_children(OpenFile &p_file, TreeItem *p_parent, const PackedStringArray &p_path, const String &p_filter) {
	LocalVector<FileDataTreeModel::Entry> nodes;
	p_file.model.get_nodes(p_path, nodes);
	const Ref<Texture2D> icon = get_editor_theme_icon(SNAME("FileDataKind"));
	for (const FileDataTreeModel::Entry &entry : nodes) {
		if (!p_filter.is_empty() && !_subtree_matches(p_file, p_path, entry, p_filter)) {
			continue;
		}
		PackedStringArray path = p_path;
		path.push_back(entry.segment);
		const String joined = FileDataTreeModel::join_path(path);
		TreeItem *item = nodes_tree->create_item(p_parent);
		item->set_text(0, entry.key);
		item->set_metadata(0, joined);
		item->set_icon(0, icon);
		item->set_icon_modulate(0, _get_color(entry.kind == FileDataTreeModel::NODE_KIND_INDEXED ? SNAME("kind_list") : SNAME("kind_object")));
		item->set_text(1, itos(entry.child_count));
		item->set_text_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
		item->set_custom_color(1, _get_color(SNAME("text_dim")));
		item->set_tooltip_text(0, p_file.model.format_path(path));
		node_items[joined] = item;
		if (!p_file.model.has_nodes(path)) {
			continue;
		}
		if (!p_filter.is_empty() || p_file.expanded.has(joined)) {
			_build_children(p_file, item, path, p_filter);
			item->set_collapsed(false);
		} else {
			nodes_tree->create_item(item); // A child without metadata: replaced when the node opens.
			item->set_collapsed(true);
		}
	}
}

void FileDataTreeDock::_build_nodes(OpenFile &p_file) {
	nodes_tree->clear();
	node_items.clear();
	TreeItem *root = nodes_tree->create_item();
	if (!p_file.model.is_valid() || !_get_error(p_file).is_empty()) {
		return;
	}
	const String filter = nodes_filter->get_text().to_lower();
	Vector<FileDataTreeModel::Attribute> attributes;
	p_file.model.get_attributes(PackedStringArray(), attributes);
	if (!attributes.is_empty() && filter.is_empty()) {
		// Values at the top of the file belong to no node: a row of their own, so they can be reached.
		TreeItem *item = nodes_tree->create_item(root);
		item->set_text(0, TTR("(top level)"));
		item->set_metadata(0, String());
		item->set_icon(0, get_editor_theme_icon(SNAME("FileDataKind")));
		item->set_icon_modulate(0, _get_color(SNAME("kind_object")));
		item->set_text(1, itos(attributes.size()));
		item->set_text_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
		item->set_custom_color(1, _get_color(SNAME("text_dim")));
		node_items[String()] = item;
	}
	_build_children(p_file, root, PackedStringArray(), filter);
	const String selected = FileDataTreeModel::join_path(p_file.node);
	if (!node_items.has(selected)) {
		p_file.node = _get_default_node(p_file);
	}
	TreeItem **item = node_items.getptr(FileDataTreeModel::join_path(p_file.node));
	if (item) {
		(*item)->select(0);
	}
}

void FileDataTreeDock::_fill_item(OpenFile &p_file, TreeItem *p_item) {
	TreeItem *child = p_item->get_first_child();
	if (!child || child->get_metadata(0).get_type() != Variant::NIL) {
		return;
	}
	p_item->remove_child(child);
	memdelete(child);
	const bool was_updating = updating;
	updating = true; // The collapsed state of the new items is no user action.
	_build_children(p_file, p_item, FileDataTreeModel::split_path(String(p_item->get_metadata(0))), String());
	updating = was_updating;
}

void FileDataTreeDock::_fill_expanded(const String &p_path) {
	OpenFile *file = _get_file();
	TreeItem **item = node_items.getptr(p_path);
	if (file && item) {
		_fill_item(*file, *item);
	}
}

void FileDataTreeDock::_node_collapsed(TreeItem *p_item) {
	OpenFile *file = _get_file();
	if (updating || !file || !p_item) {
		return;
	}
	const String path = p_item->get_metadata(0);
	if (p_item->is_collapsed()) {
		file->expanded.erase(path);
	} else {
		file->expanded.insert(path);
		// The Tree creates no items during a mouse event: filled after it.
		callable_mp(this, &FileDataTreeDock::_fill_expanded).call_deferred(path);
	}
}

void FileDataTreeDock::_node_selected() {
	OpenFile *file = _get_file();
	TreeItem *item = nodes_tree->get_selected();
	if (updating || !file || !item) {
		return;
	}
	file->node = FileDataTreeModel::split_path(String(item->get_metadata(0)));
	search_index = -1;
	message = String();
	_update_attributes();
	_update_state();
}

void FileDataTreeDock::_node_activated() {
	OpenFile *file = _get_file();
	TreeItem *item = nodes_tree->get_selected();
	if (!file || !item) {
		return;
	}
	if (file->model.is_record_list(file->node) && file->resource.is_valid() && FileDataTablesDock::get_singleton()) {
		// A list of records is a table: the Tables dock shows the file.
		FileDataTablesDock::get_singleton()->edit(file->resource);
		FileDataTablesDock::get_singleton()->make_visible();
		return;
	}
	if (item->get_first_child()) {
		item->set_collapsed(!item->is_collapsed());
	}
}

void FileDataTreeDock::_node_mouse_selected(const Vector2 &p_position, int p_button) {
	OpenFile *file = _get_file();
	if (MouseButton(p_button) != MouseButton::RIGHT || updating || !file) {
		return;
	}
	const bool editing = _is_editing();
	const bool root = file->node.is_empty();
	node_menu->clear();
	node_menu->add_item(TTR("Add Node"), NODE_ADD);
	node_menu->add_item(TTR("Duplicate"), NODE_DUPLICATE);
	node_menu->add_item(TTR("Rename"), NODE_RENAME);
	node_menu->add_item(TTR("Delete"), NODE_DELETE);
	node_menu->add_separator();
	node_menu->add_item(TTR("Move Up"), NODE_MOVE_UP);
	node_menu->add_item(TTR("Move Down"), NODE_MOVE_DOWN);
	node_menu->add_separator();
	node_menu->add_item(TTR("Copy Path"), NODE_COPY_PATH);
	for (const int id : { NODE_ADD, NODE_DUPLICATE, NODE_RENAME, NODE_DELETE, NODE_MOVE_UP, NODE_MOVE_DOWN }) {
		node_menu->set_item_disabled(node_menu->get_item_index(id), !editing || (root && id != NODE_ADD));
	}
	node_menu->set_position(nodes_tree->get_screen_position() + p_position);
	node_menu->reset_size();
	node_menu->popup();
}

void FileDataTreeDock::_select_node(OpenFile &p_file, const PackedStringArray &p_path) {
	p_file.node = p_path;
	for (int i = 0; i < p_path.size(); i++) {
		p_file.expanded.insert(FileDataTreeModel::join_path(_slice_path(p_path, i)));
	}
	_update();
}

// Attributes

String FileDataTreeDock::_get_selected_attribute() const {
	TreeItem *item = attribute_tree->get_selected();
	return item ? String(item->get_metadata(0)) : String();
}

void FileDataTreeDock::_update_attributes() {
	const String selected = _get_selected_attribute();
	attribute_tree->clear();
	TreeItem *root = attribute_tree->create_item();
	OpenFile *file = _get_file();
	if (!file || !file->model.is_valid() || !_get_error(*file).is_empty()) {
		return;
	}
	const bool editing = _is_editing();
	const String query = search_edit->get_text().to_lower();
	Vector<FileDataTreeModel::Attribute> attributes;
	const Ref<DataLayout> layout = _get_layout(*file, file->node);
	layout_button->set_text(vformat(TTR("Layout: %s"), layout.is_valid() ? layout->get_path().get_file().get_basename() : TTR("none")) + String(U" \u25BE"));
	layout_button->get_popup()->set_item_checked(0, layout.is_null());
	file->model.get_attributes(file->node, attributes, layout);
	// A node found by its own name shows all its attributes.
	bool any_match = false;
	for (const FileDataTreeModel::Attribute &attribute : attributes) {
		any_match = any_match || FileDataTreeModel::attribute_matches(attribute, query);
	}
	const String select = search_attribute.is_empty() ? selected : search_attribute;
	search_attribute = String();
	for (const FileDataTreeModel::Attribute &attribute : attributes) {
		const String value_text = FileDataTreeModel::get_attribute_text(attribute);
		if (any_match && !FileDataTreeModel::attribute_matches(attribute, query)) {
			continue;
		}
		TreeItem *item = attribute_tree->create_item(root);
		if (item->get_index() % 2 == 1) {
			// Every second row, with the stripe color of the editor theme's grids (`tree-dock-view.png`).
			const Color stripe = get_theme_color(SNAME("row_stripe_color"), SNAME("DataTableGrid"));
			for (int column = 0; column < attribute_tree->get_columns(); column++) {
				item->set_custom_bg_color(column, stripe);
			}
		}
		item->set_metadata(0, attribute.segment);
		item->set_text(0, attribute.name);
		item->set_text(1, FileDataTreeModel::get_attribute_type_name(attribute));
		item->set_text(2, value_text);
		item->set_tooltip_text(2, value_text);
		const bool own_text = !attribute.cell_text.is_empty();
		if (attribute.type == Variant::NIL) {
			item->set_custom_color(2, _get_color(SNAME("text_dim")));
		} else if (own_text) {
			item->set_custom_color(2, _get_color(SNAME("type_name")));
		} else if (attribute.type == Variant::INT || attribute.type == Variant::FLOAT) {
			item->set_custom_color(2, _get_color(SNAME("number")));
		}
		item->set_editable(2, editing && (own_text || attribute.type != Variant::BOOL));
		if (attribute.segment == select) {
			item->select(2);
			attribute_tree->scroll_to_item(item);
		}
	}
}

void FileDataTreeDock::_attribute_edited() {
	OpenFile *file = _get_file();
	TreeItem *item = attribute_tree->get_edited();
	if (updating || !file || !item || attribute_tree->get_edited_column() != 2) {
		return;
	}
	PackedStringArray path = file->node;
	path.push_back(String(item->get_metadata(0)));
	const Variant old_value = file->model.get_value(path);
	Variant value;
	// A value that does not fit the type (of the DataLayout of the node, #810 L3a) is refused; nothing is written.
	// A value of the format is read by the format.
	const String refusal = file->model.get_cell_text(path).is_empty() ? FileDataTreeModel::read_typed_value(_get_layout(*file, file->node), item->get_text(0), old_value, item->get_text(2), value) : file->model.read_cell_text(item->get_text(2), value);
	if (!refusal.is_empty()) {
		_show_message(refusal);
		_queue_update();
		return;
	}
	if (value.get_type() == old_value.get_type() && value == old_value) {
		_queue_update();
		return;
	}
	if (!_run_edits(TTR("Edit Value"), { file->model.make_set_value(path, value) }, true)) {
		_queue_update();
	}
}

void FileDataTreeDock::_toggle_bool(const String &p_segment) {
	OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	PackedStringArray path = file->node;
	path.push_back(p_segment);
	// A bool by the DataLayout may be held as text (`false` in XML): it toggles by what it reads as.
	Variant flag = file->model.get_value(path);
	Variant typed;
	if (flag.get_type() == Variant::STRING && FileDataTreeModel::parse_value(flag, Variant::BOOL, typed)) {
		flag = typed;
	}
	_run_edits(TTR("Edit Value"), { file->model.make_set_value(path, !bool(flag)) }, true);
}

void FileDataTreeDock::_attribute_activated() {
	TreeItem *item = attribute_tree->get_selected();
	OpenFile *file = _get_file();
	if (!item || !file || !_is_editing()) {
		return;
	}
	const String segment = item->get_metadata(0);
	PackedStringArray path = file->node;
	path.push_back(segment);
	const int column = attribute_tree->get_selected_column();
	if (column == 2 && file->model.get_value(path).get_type() == Variant::BOOL && file->model.get_cell_text(path).is_empty()) {
		_toggle_bool(segment);
	} else if (column == 1) {
		type_menu->clear();
		for (const Variant::Type type : file->model.get_attribute_types(path)) {
			type_menu->add_radio_check_item(FileDataTreeModel::get_type_name(type), type);
			type_menu->set_item_checked(type_menu->get_item_index(type), type == file->model.get_value(path).get_type());
		}
		type_menu->set_position(DisplayServer::get_singleton()->mouse_get_position());
		type_menu->reset_size();
		type_menu->popup();
	}
}

void FileDataTreeDock::_attribute_mouse_selected(const Vector2 &p_position, int p_button) {
	OpenFile *file = _get_file();
	if (MouseButton(p_button) != MouseButton::RIGHT || updating || !file) {
		return;
	}
	const bool editing = _is_editing();
	const String segment = _get_selected_attribute();
	// Keep the type menu alive: it is reused as submenu and as the popup of the type column.
	attribute_menu->clear(false);
	attribute_menu->add_item(TTR("Add Attribute"), ATTRIBUTE_ADD);
	attribute_menu->add_item(TTR("Rename"), ATTRIBUTE_RENAME);
	attribute_menu->add_item(TTR("Delete"), ATTRIBUTE_DELETE);
	attribute_menu->add_separator();
	PackedStringArray path = file->node;
	path.push_back(segment);
	type_menu->clear();
	for (const Variant::Type type : file->model.get_attribute_types(path)) {
		type_menu->add_radio_check_item(FileDataTreeModel::get_type_name(type), type);
		type_menu->set_item_checked(type_menu->get_item_index(type), type == file->model.get_value(path).get_type());
	}
	attribute_menu->add_submenu_node_item(TTR("Change Type"), type_menu, ATTRIBUTE_TYPE_BASE);
	attribute_menu->add_separator();
	attribute_menu->add_item(TTR("Copy Path"), ATTRIBUTE_COPY_PATH);
	attribute_menu->add_item(TTR("Copy Value"), ATTRIBUTE_COPY_VALUE);
	for (const int id : { ATTRIBUTE_ADD, ATTRIBUTE_RENAME, ATTRIBUTE_DELETE, ATTRIBUTE_TYPE_BASE }) {
		attribute_menu->set_item_disabled(attribute_menu->get_item_index(id), !editing || (id != ATTRIBUTE_ADD && segment.is_empty()));
	}
	attribute_menu->set_position(attribute_tree->get_screen_position() + p_position);
	attribute_menu->reset_size();
	attribute_menu->popup();
}

void FileDataTreeDock::_search_changed(const String &p_text) {
	search_index = -1;
	_update_attributes();
}

void FileDataTreeDock::_search_submitted(const String &p_text) {
	OpenFile *file = _get_file();
	if (!file || p_text.is_empty()) {
		return;
	}
	// Enter goes to the next node that holds the text in a name or a value, and selects the attribute that has it.
	PackedStringArray node;
	String attribute;
	search_index++;
	if (!file->model.find_match(p_text, search_index, node, attribute)) {
		search_index = -1;
		_show_message(vformat(TTR("No match for \"%s\"."), p_text));
		return;
	}
	search_attribute = attribute;
	_select_node(*file, node);
}

// State

void FileDataTreeDock::_update_state() {
	OpenFile *file = _get_file();
	const bool has_file = file != nullptr;
	content_box->set_visible(has_file);
	empty_box->set_visible(!has_file);
	if (!has_file) {
		mode_switch->set_document(Ref<EditorDataDocument>(), EditorDataDocument::tree_dock());
		return;
	}
	if (mode_switch->get_document() != file->document) {
		mode_switch->set_document(file->document, EditorDataDocument::tree_dock());
	}
	const bool editing = _is_editing();
	const String error = _get_error(*file);
	const bool root = file->node.is_empty();
	const String segment = _get_selected_attribute();

	// The node buttons, off in View Mode (`tree-dock-view.png`).
	node_add_button->set_disabled(!editing);
	node_duplicate_button->set_disabled(!editing || root);
	node_delete_button->set_disabled(!editing || root);
	bool can_rename = editing && !root;
	if (can_rename) {
		can_rename = file->model.get_kind(_slice_path(file->node, file->node.size() - 1)) != FileDataTreeModel::NODE_KIND_INDEXED;
	}
	node_rename_button->set_disabled(!can_rename);
	node_up_button->set_disabled(!editing || root || _get_sibling_target(*file, true) < 0);
	node_down_button->set_disabled(!editing || root || _get_sibling_target(*file, false) < 0);
	attribute_add_button->set_disabled(!editing);
	attribute_rename_button->set_disabled(!editing || segment.is_empty() || file->model.get_kind(file->node) == FileDataTreeModel::NODE_KIND_INDEXED);
	attribute_delete_button->set_disabled(!editing || segment.is_empty());
	undo_button->set_disabled(!editing || !file->document->has_undo());
	redo_button->set_disabled(!editing || !file->document->has_redo());

	const String path = file->model.format_path(file->node);
	path_label->set_text(path.is_empty() ? TTR("(top level)") : path);

	const String name = _file_path_of(file->resource).get_file();
	notice_bar->set_visible(!editing);
	if (!error.is_empty()) {
		notice_label->set_text(error);
	} else {
		notice_label->set_text(vformat(TTR("View Mode: this tree mirrors %s. Edit the file in the script editor, or switch to Edit Mode."), name));
	}
	_update_status();
}

void FileDataTreeDock::_update_status() {
	const OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	int count = 0;
	if (_get_error(*file).is_empty() && file->model.is_valid()) {
		count = file->model.count_nodes(PackedStringArray());
		// The "(top level)" row of the Nodes list counts as a node too.
		Vector<FileDataTreeModel::Attribute> top_attributes;
		file->model.get_attributes(PackedStringArray(), top_attributes);
		count += top_attributes.is_empty() ? 0 : 1;
	}
	String text = _file_path_of(file->resource).get_file() + String(U" \u00B7 ") + vformat(TTRN("%d node", "%d nodes", count), count);
	const bool editing = _is_editing();
	if (!editing) {
		text += String(U" \u00B7 ") + TTR("read-only");
	}
	if (!message.is_empty()) {
		text += String(U" \u00B7 ") + message;
	}
	status_label->set_text(text);
	String note = file->notice;
	if (note.is_empty() && editing) {
		note = TTR("Locked while this file is open in the script editor.");
	}
	lock_label->set_text(note);
}

void FileDataTreeDock::_update() {
	update_queued = false;
	update_hidden = is_inside_tree() && !is_visible_in_tree();
	if (update_hidden) {
		return; // The text can change many times until the dock is shown.
	}
	updating = true;
	OpenFile *file = _get_file();
	if (file) {
		_sync(*file);
	}
	_update_files();
	if (file) {
		_build_nodes(*file);
	} else {
		nodes_tree->clear();
		node_items.clear();
	}
	_update_attributes();
	updating = false;
	_update_state();
}

void FileDataTreeDock::_queue_update() {
	if (update_queued) {
		return;
	}
	update_queued = true;
	callable_mp(this, &FileDataTreeDock::_update).call_deferred();
}

void FileDataTreeDock::_document_changed() {
	_queue_update();
}

Ref<DataLayout> FileDataTreeDock::_get_layout(const OpenFile &p_file, const PackedStringArray &p_path) const {
	const Ref<DataLayout> *own = p_file.layouts.getptr(FileDataTreeModel::join_path(p_path));
	if (own) {
		return *own;
	}
	const PackedStringArray parent = p_path.is_empty() ? PackedStringArray() : _slice_path(p_path, p_path.size() - 1);
	if (!p_path.is_empty() && p_file.model.get_kind(parent) == FileDataTreeModel::NODE_KIND_INDEXED) {
		const Ref<DataLayout> *list = p_file.layouts.getptr(FileDataTreeModel::join_path(parent));
		return list ? *list : Ref<DataLayout>();
	}
	return Ref<DataLayout>();
}

void FileDataTreeDock::_store_layouts(const OpenFile &p_file) {
	const String path = _file_path_of(p_file.resource);
	if (path.is_empty()) {
		return;
	}
	Dictionary layouts;
	for (const KeyValue<String, Ref<DataLayout>> &entry : p_file.layouts) {
		if (entry.value.is_valid() && !entry.value->get_path().is_empty()) {
			layouts[entry.key] = entry.value->get_path();
		}
	}
	DataTransferMemory::store_tree_layouts(path, layouts);
}

void FileDataTreeDock::_layout_menu_id_pressed(int p_id) {
	OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	if (p_id == 0) {
		file->layouts.erase(FileDataTreeModel::join_path(file->node));
		_store_layouts(*file);
		_update_attributes();
	} else {
		if (!layout_dialog) {
			layout_dialog = memnew(EditorFileDialog);
			layout_dialog->set_title(TTR("Load DataLayout"));
			layout_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
			layout_dialog->add_filter("*.tres, *.res", TTR("DataLayout"));
			layout_dialog->connect("file_selected", callable_mp(this, &FileDataTreeDock::_layout_file_selected));
			add_child(layout_dialog);
		}
		layout_dialog->popup_file_dialog();
	}
}

void FileDataTreeDock::_layout_file_selected(const String &p_path) {
	OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	const Ref<DataLayout> layout = ResourceLoader::load(p_path);
	if (layout.is_null()) {
		_show_message(vformat(TTR("%s is no DataLayout."), p_path.get_file()));
		return;
	}
	file->layouts[FileDataTreeModel::join_path(file->node)] = layout;
	_store_layouts(*file);
	_show_message(vformat(TTR("Layout %s: the types of the attributes come from it."), p_path.get_file()));
	_update_attributes();
}

void FileDataTreeDock::_commit_cell_edit() {
	// Ctrl+S and Save All take what is typed in a Value cell (#810): its line editor submits it, as Enter does.
	if (!attribute_tree->is_editing()) {
		return;
	}
	const TypedArray<Node> editors = attribute_tree->find_children("*", "LineEdit", true, false);
	for (int i = 0; i < editors.size(); i++) {
		LineEdit *editor = Object::cast_to<LineEdit>(editors[i]);
		if (editor && editor->is_visible_in_tree()) {
			editor->emit_signal(SceneStringName(text_submitted), editor->get_text());
			return;
		}
	}
}

void FileDataTreeDock::_show_message(const String &p_message) {
	message = p_message;
	_update_status();
}

// Edits

bool FileDataTreeDock::_ask_comment_loss(bool p_value_edit) {
	OpenFile *file = _get_file();
	const int comments = file && file->document.is_valid() ? file->document->get_comments_lost_by_dock_edit() : 0;
	if (comments > 0) {
		// The writer of this format rewrites the file: ask once per file before its comments go (never a silent loss).
		const String node = p_value_edit ? file->model.format_path(file->node) : String();
		comment_dialog->set_text(FileDataTreeModel::get_comment_question(_file_path_of(file->resource).get_file(), comments, node.is_empty() && p_value_edit ? TTR("the root") : node));
		DataTransferStyle::popup_in_editor(comment_dialog, Size2());
	}
	return comments > 0;
}

void FileDataTreeDock::_sync(OpenFile &p_file) {
	// The tree is read again only when the text of the document changed (a typing pause, an undo, an edit of this dock).
	const String text = p_file.document.is_valid() ? p_file.document->get_text() : String();
	if (!p_file.synced || p_file.model.get_source() != text) {
		p_file.model.setup(p_file.format, text);
		p_file.synced = true;
	}
}

void FileDataTreeDock::_comment_loss_accepted() {
	OpenFile *file = _get_file();
	if (file && file->document.is_valid()) {
		file->document->accept_comment_loss();
		_show_message(TTR("Comments will be removed. Repeat the edit."));
	}
}

bool FileDataTreeDock::_run_edits(const String &p_name, const Vector<Dictionary> &p_edits, bool p_value_edit) {
	OpenFile *file = _get_file();
	if (!file || !_is_editing()) {
		return false;
	}
	_sync(*file);
	const String before = file->document->get_text();
	String text = before;
	bool rewritten = false;
	for (const Dictionary &edit : p_edits) {
		const Ref<DataResult> result = file->format->edit_text(text, edit);
		if (result.is_null() || result->get_error() != OK) {
			_show_message(result.is_valid() && !result->get_error_message().is_empty() ? result->get_error_message() : vformat(TTR("Not done: %s"), error_names[result.is_valid() ? result->get_error() : ERR_BUG]));
			_queue_update();
			return false;
		}
		rewritten = rewritten || !result->get_warnings().is_empty();
		text = result->get_value();
	}
	if (text == before) {
		_show_message(TTR("Nothing changed."));
		_queue_update();
		return false;
	}
	// The format could not keep the comments and the spelling of the text: ask once per file before they are lost (#810).
	if (rewritten && _ask_comment_loss(p_value_edit)) {
		_queue_update();
		return false;
	}
	file->notice = rewritten ? TTR("Comments and formatting were rewritten by the last edit.") : String();
	file->document->commit_text(text, p_name);
	message = p_name;
	_queue_update();
	return true;
}

void FileDataTreeDock::_delete_node() {
	OpenFile *file = _get_file();
	if (!file || file->node.is_empty() || !_is_editing()) {
		return;
	}
	const PackedStringArray removed = file->node;
	const String refusal = file->model.get_refusal(removed, true);
	if (!refusal.is_empty()) {
		_show_message(refusal);
		return;
	}
	if (_run_edits(TTR("Delete Node"), { file->model.make_remove(removed) })) {
		file->node = _slice_path(removed, removed.size() - 1);
	}
}

int FileDataTreeDock::_get_sibling_target(const OpenFile &p_file, bool p_up) const {
	if (p_file.node.is_empty()) {
		return -1;
	}
	const PackedStringArray parent = _slice_path(p_file.node, p_file.node.size() - 1);
	LocalVector<FileDataTreeModel::Entry> siblings;
	p_file.model.get_children(parent, 0, -1, siblings);
	int index = -1;
	for (int i = 0; i < (int)siblings.size(); i++) {
		if (siblings[i].segment == p_file.node[p_file.node.size() - 1]) {
			index = i;
			break;
		}
	}
	if (index < 0) {
		return -1;
	}
	// The neighbor is the next node; attributes in between do not count.
	for (int i = index + (p_up ? -1 : 1); i >= 0 && i < (int)siblings.size(); i += p_up ? -1 : 1) {
		if (siblings[i].kind != FileDataTreeModel::NODE_KIND_VALUE) {
			return i;
		}
	}
	return -1;
}

void FileDataTreeDock::_node_action(int p_action) {
	OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	const String segment = file->node.is_empty() ? String() : file->node[file->node.size() - 1];
	const PackedStringArray parent = file->node.is_empty() ? PackedStringArray() : _slice_path(file->node, file->node.size() - 1);
	switch (p_action) {
		case NODE_COPY_PATH: {
			DisplayServer::get_singleton()->clipboard_set(file->model.format_path(file->node));
			_show_message(TTR("Path copied."));
		} break;
		case NODE_ADD: {
			if (_is_editing()) {
				const bool indexed = file->model.get_kind(file->node) == FileDataTreeModel::NODE_KIND_INDEXED;
				_name_dialog_requested(NAME_ADD_NODE, FileDataTreeModel::join_path(file->node), indexed ? String() : file->model.get_unique_name(file->node, "node"));
			}
		} break;
		case NODE_RENAME: {
			if (_is_editing() && !file->node.is_empty()) {
				_name_dialog_requested(NAME_RENAME_NODE, FileDataTreeModel::join_path(file->node), file->model.get_shown_name(file->node));
			}
		} break;
		case NODE_DELETE: {
			if (file->node.is_empty() || !_is_editing()) {
				return;
			}
			const String question = file->model.get_delete_question(file->node);
			if (!question.is_empty()) {
				delete_dialog->set_text(question); // A node with children: ask first (#810 E5).
				DataTransferStyle::popup_in_editor(delete_dialog, Size2());
				return;
			}
			_delete_node();
		} break;
		case NODE_DUPLICATE: {
			if (file->node.is_empty() || !_is_editing()) {
				return;
			}
			const String refusal = file->model.get_refusal(file->node, false);
			if (!refusal.is_empty()) {
				_show_message(refusal);
				return;
			}
			const Variant copy = file->model.get_container(file->node);
			if (copy.get_type() == Variant::NIL) {
				return;
			}
			Vector<Dictionary> edits;
			PackedStringArray duplicate_path = parent;
			if (file->model.get_kind(parent) == FileDataTreeModel::NODE_KIND_INDEXED) {
				const String added = file->model.get_new_segment(parent, String());
				edits.push_back(file->model.make_add_value(parent, String(), copy));
				duplicate_path.push_back(added);
				if (segment.is_valid_int()) {
					edits.push_back(file->model.make_move(duplicate_path, segment.to_int() + 1));
					duplicate_path.set(duplicate_path.size() - 1, itos(segment.to_int() + 1));
				}
			} else {
				const String key = file->model.get_copy_name(file->node);
				if (key.is_empty()) {
					_show_message(vformat(TTR("\"%s\" has no free key for a copy. Add a node and type its key."), file->model.get_shown_name(file->node)));
					return;
				}
				duplicate_path.push_back(file->model.get_new_segment(parent, key));
				edits.push_back(file->model.make_add_value(parent, key, copy));
			}
			if (_run_edits(TTR("Duplicate Node"), edits)) {
				file->node = duplicate_path;
			}
		} break;
		case NODE_MOVE_UP:
		case NODE_MOVE_DOWN: {
			const int target = _get_sibling_target(*file, p_action == NODE_MOVE_UP);
			if (target < 0 && !file->node.is_empty()) {
				_show_message(p_action == NODE_MOVE_UP ? TTR("The node is already the first one.") : TTR("The node is already the last one.")); // Bug 37.
				return;
			}
			if (target < 0 || !_is_editing()) {
				return;
			}
			const String refusal = file->model.get_refusal(file->node, false);
			if (!refusal.is_empty()) {
				_show_message(refusal);
				return;
			}
			if (_run_edits(p_action == NODE_MOVE_UP ? TTR("Move Node Up") : TTR("Move Node Down"), { file->model.make_move(file->node, target) })) {
				PackedStringArray moved = parent;
				moved.push_back(segment.is_valid_int() ? itos(target) : segment); // A list renumbers; a named node keeps its name.
				file->node = moved;
			}
		} break;
	}
}

void FileDataTreeDock::_attribute_action(int p_action) {
	OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	const String segment = _get_selected_attribute();
	PackedStringArray path = file->node;
	path.push_back(segment);
	switch (p_action) {
		case ATTRIBUTE_COPY_PATH: {
			DisplayServer::get_singleton()->clipboard_set(file->model.format_path(segment.is_empty() ? file->node : path));
			_show_message(TTR("Path copied."));
		} break;
		case ATTRIBUTE_COPY_VALUE: {
			if (!segment.is_empty()) {
				const Variant value = file->model.get_value(path);
				const String cell_text = file->model.get_cell_text(path);
				DisplayServer::get_singleton()->clipboard_set(!cell_text.is_empty() ? cell_text : (value.get_type() == Variant::ARRAY ? JSON::stringify(value) : String(value)));
				_show_message(TTR("Value copied."));
			}
		} break;
		case ATTRIBUTE_ADD: {
			if (_is_editing()) {
				const bool indexed = file->model.get_kind(file->node) == FileDataTreeModel::NODE_KIND_INDEXED;
				_name_dialog_requested(NAME_ADD_ATTRIBUTE, FileDataTreeModel::join_path(file->node), indexed ? String() : file->model.get_unique_name(file->node, "attribute"));
			}
		} break;
		case ATTRIBUTE_RENAME: {
			if (_is_editing() && !segment.is_empty()) {
				_name_dialog_requested(NAME_RENAME_ATTRIBUTE, FileDataTreeModel::join_path(path), file->model.get_shown_name(path));
			}
		} break;
		case ATTRIBUTE_DELETE: {
			if (!segment.is_empty()) {
				_run_edits(TTR("Delete Attribute"), { file->model.make_remove(path) });
			}
		} break;
	}
}

void FileDataTreeDock::_type_chosen(int p_id) {
	const String segment = _get_selected_attribute();
	if (!segment.is_empty()) {
		_set_attribute_type(segment, Variant::Type(p_id));
	}
}

void FileDataTreeDock::_set_attribute_type(const String &p_segment, Variant::Type p_type) {
	OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	PackedStringArray path = file->node;
	path.push_back(p_segment);
	const Variant old_value = file->model.get_value(path);
	if (old_value.get_type() == p_type) {
		return;
	}
	Variant value;
	const String cell_text = file->model.get_cell_text(path);
	if (p_type == Variant::STRING && old_value.get_type() != Variant::NIL && !cell_text.is_empty()) {
		value = cell_text; // The text that was shown, not the one of its Dictionary.
	} else if (!FileDataTreeModel::convert_value(old_value, p_type, value)) {
		_show_message(vformat(TTR("\"%s\" cannot become a %s."), cell_text.is_empty() ? FileDataTreeModel::get_value_text(old_value) : cell_text, FileDataTreeModel::get_type_name(p_type)));
		return;
	}
	_run_edits(TTR("Change Attribute Type"), { file->model.make_set_value(path, value) }, true);
}

void FileDataTreeDock::_name_dialog_requested(NameDialogAction p_action, const String &p_target, const String &p_text) {
	const OpenFile *file = _get_file();
	ERR_FAIL_NULL(file);
	name_action = p_action;
	name_target = p_target;
	const bool adds = p_action == NAME_ADD_NODE || p_action == NAME_ADD_ATTRIBUTE;
	const bool indexed = adds && file->model.get_kind(FileDataTreeModel::split_path(p_target)) == FileDataTreeModel::NODE_KIND_INDEXED;
	name_dialog->set_ok_button_text(adds ? TTR("Add") : TTR("Rename"));
	switch (p_action) {
		case NAME_ADD_NODE:
			name_dialog->set_title(TTR("Add Node"));
			break;
		case NAME_RENAME_NODE:
			name_dialog->set_title(TTR("Rename Node"));
			break;
		case NAME_ADD_ATTRIBUTE:
			name_dialog->set_title(TTR("Add Attribute"));
			break;
		case NAME_RENAME_ATTRIBUTE:
			name_dialog->set_title(TTR("Rename Attribute"));
			break;
	}
	name_edit->get_parent_control()->set_visible(!indexed);
	name_type->get_parent_control()->set_visible(adds);
	name_type->clear();
	if (p_action == NAME_ADD_NODE) {
		name_type->add_item(TTR("Object"), FileDataTreeModel::NODE_KIND_NAMED);
		name_type->add_item(TTR("List"), FileDataTreeModel::NODE_KIND_INDEXED);
	} else if (p_action == NAME_ADD_ATTRIBUTE) {
		for (const Variant::Type type : file->model.get_attribute_types(FileDataTreeModel::split_path(p_target))) {
			name_type->add_item(FileDataTreeModel::get_type_name(type), type);
		}
		name_type->select(0);
	}
	name_edit->set_text(p_text);
	name_dialog->reset_size();
	DataTransferStyle::popup_in_editor(name_dialog, Size2(380, 0) * EDSCALE);
	name_edit->select_all();
	name_edit->grab_focus();
	_name_text_changed(p_text);
}

void FileDataTreeDock::_name_text_changed(const String &p_text) {
	const OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	const String text = p_text.strip_edges();
	const bool indexed = !name_edit->get_parent_control()->is_visible();
	String note;
	if (!indexed) {
		if (text.is_empty()) {
			note = TTR("Enter a name.");
		} else {
			const bool renames = name_action == NAME_RENAME_NODE || name_action == NAME_RENAME_ATTRIBUTE;
			const PackedStringArray target = FileDataTreeModel::split_path(name_target);
			const PackedStringArray parent = renames ? _slice_path(target, target.size() - 1) : target;
			LocalVector<FileDataTreeModel::Entry> siblings;
			file->model.get_children(parent, 0, -1, siblings);
			for (const FileDataTreeModel::Entry &sibling : siblings) {
				if ((sibling.key == text || sibling.segment == text) && !(renames && sibling.segment == target[target.size() - 1])) {
					note = TTR("A child with this name exists.");
					break;
				}
			}
			if (renames && note.is_empty() && text == file->model.get_shown_name(target)) {
				note = TTR("This is the name already.");
			}
		}
	}
	name_message->set_text(note);
	name_dialog->get_ok_button()->set_disabled(!note.is_empty());
}

void FileDataTreeDock::_name_confirmed() {
	OpenFile *file = _get_file();
	if (!file || !_is_editing()) {
		return;
	}
	_sync(*file);
	const String text = name_edit->get_text().strip_edges();
	const PackedStringArray target = FileDataTreeModel::split_path(name_target);
	switch (name_action) {
		case NAME_ADD_NODE: {
			const int kind = name_type->get_selected_id();
			// A new entry of a list with a DataLayout starts with all its variables (#810 L2).
			const FileDataTreeModel::NodeKind target_kind = file->model.get_kind(target);
			const Ref<DataLayout> layout = target_kind == FileDataTreeModel::NODE_KIND_INDEXED ? _get_layout(*file, target) : Ref<DataLayout>();
			const String added = file->model.get_new_segment(target, text);
			const Dictionary edit = layout.is_valid() ? file->model.make_add_value(target, String(), FileDataTreeModel::make_record(layout)) : file->model.make_add_container(target, text, FileDataTreeModel::NodeKind(kind));
			if (_run_edits(TTR("Add Node"), { edit }) && target_kind == FileDataTreeModel::NODE_KIND_NAMED) {
				PackedStringArray node = target;
				node.push_back(added);
				file->node = node;
				file->expanded.insert(name_target);
			}
		} break;
		case NAME_RENAME_NODE: {
			const String renamed_segment = file->model.get_renamed_segment(target, text);
			if (_run_edits(TTR("Rename Node"), { file->model.make_rename(target, text) })) {
				PackedStringArray renamed = _slice_path(target, target.size() - 1);
				renamed.push_back(renamed_segment);
				file->node = renamed;
			}
		} break;
		case NAME_ADD_ATTRIBUTE: {
			const Variant::Type type = Variant::Type(name_type->get_selected_id());
			_run_edits(TTR("Add Attribute"), { file->model.make_add_value(target, text, _default_value(type)) });
		} break;
		case NAME_RENAME_ATTRIBUTE: {
			_run_edits(TTR("Rename Attribute"), { file->model.make_rename(target, text) });
		} break;
	}
}

void FileDataTreeDock::_undo() {
	OpenFile *file = _get_file();
	if (file && _is_editing()) {
		const String name = file->document->undo();
		_show_message(name.is_empty() ? TTR("Nothing to undo.") : vformat(TTR("Undo: %s"), name));
		_queue_update();
	}
}

void FileDataTreeDock::_redo() {
	OpenFile *file = _get_file();
	if (file && _is_editing()) {
		const String name = file->document->redo();
		_show_message(name.is_empty() ? TTR("Nothing to redo.") : vformat(TTR("Redo: %s"), name));
		_queue_update();
	}
}

// Setup

void FileDataTreeDock::_apply_style() {
	// The controls get their look from the editor theme (type variations of DataFileStyles); items are colored from its palette.
	for (Button *button : { node_add_button, node_duplicate_button, node_rename_button, node_delete_button, node_up_button, node_down_button, attribute_add_button, attribute_rename_button, attribute_delete_button, undo_button, redo_button }) {
		button->set_theme_type_variation(SNAME("FileDataButton"));
		button->set_custom_minimum_size(Size2(24, 24) * EDSCALE);
	}
	layout_button->set_theme_type_variation(SNAME("FileDataFlatButton"));
	for (LineEdit *edit : { files_filter, nodes_filter, search_edit, name_edit }) {
		edit->set_theme_type_variation(SNAME("FileDataLineEdit"));
	}
	name_type->set_theme_type_variation(SNAME("FileDataOptionButton"));
	nodes_tree->set_theme_type_variation(SNAME("FileDataNodeList"));
	attribute_tree->set_theme_type_variation(SNAME("FileDataAttributeTable"));
	for (PanelContainer *bar : { files_head, nodes_head, toolbar }) {
		bar->set_theme_type_variation(SNAME("FileDataHeadBar"));
	}
	path_bar->set_theme_type_variation(SNAME("FileDataHeaderCell"));
	notice_bar->set_theme_type_variation(SNAME("FileDataNoticeBar"));
	status_bar->set_theme_type_variation(SNAME("FileDataTitleBar"));
	left_panel->set_theme_type_variation(SNAME("FileDataPanel"));
	right_panel->set_theme_type_variation(SNAME("FileDataPanel"));
	for (Label *label : { files_head_label, nodes_head_label }) {
		label->set_theme_type_variation(SNAME("FileDataSmallHeadLabel"));
	}
	path_label->set_theme_type_variation(SNAME("FileDataPathLabel"));
	notice_label->set_theme_type_variation(SNAME("FileDataNoticeLabel"));
	status_label->set_theme_type_variation(SNAME("FileDataSmallDimLabel"));
	lock_label->set_theme_type_variation(SNAME("FileDataSmallDimLabel"));
	empty_label->set_theme_type_variation(SNAME("FileDataLabel"));
	name_message->set_theme_type_variation(SNAME("FileDataWarningLabel"));
	if (updating) {
		return;
	}
	_queue_update();
}

void FileDataTreeDock::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (FileSystemDock::get_singleton()) {
				FileSystemDock::get_singleton()->connect(SNAME("resource_removed"), callable_mp(this, &FileDataTreeDock::resource_removed));
				FileSystemDock::get_singleton()->connect(SNAME("file_removed"), callable_mp(this, &FileDataTreeDock::file_removed));
				FileSystemDock::get_singleton()->connect(SNAME("folder_removed"), callable_mp(this, &FileDataTreeDock::folder_removed));
				FileSystemDock::get_singleton()->connect(SNAME("files_moved"), callable_mp(this, &FileDataTreeDock::file_moved));
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			if (attribute_tree) {
				_apply_style();
			}
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (update_hidden && is_visible_in_tree()) {
				_queue_update();
			}
		} break;
	}
}

void FileDataTreeDock::shortcut_input(const Ref<InputEvent> &p_event) {
	if (!is_visible_in_tree() || !p_event->is_pressed() || !_is_editing()) {
		return;
	}
	Control *focus = get_viewport() ? get_viewport()->gui_get_focus_owner() : nullptr;
	if (!focus || !is_ancestor_of(focus) || Object::cast_to<LineEdit>(focus)) {
		return;
	}
	if (ED_IS_SHORTCUT("ui_undo", p_event)) {
		_undo();
		accept_event();
	} else if (ED_IS_SHORTCUT("ui_redo", p_event)) {
		_redo();
		accept_event();
	}
}

// Deleted in the FileSystem dock: the file closes, as in the Script tab. A file that another program deleted stays open as
// unsaved (EditorDataDocument::check_missing()).

void FileDataTreeDock::resource_removed(const Ref<Resource> &p_resource) {
	for (OpenFile &file : open_files) {
		if (file.resource == p_resource) {
			file.listed_path = p_resource->get_path(); // Another one after Save As.
		}
	}
}

void FileDataTreeDock::file_removed(const String &p_file) {
	for (int i = (int)open_files.size() - 1; i >= 0; i--) {
		if (_get_listed_path(open_files[i]) == p_file) {
			_close_file(i);
		}
	}
}

void FileDataTreeDock::folder_removed(const String &p_folder) {
	for (int i = (int)open_files.size() - 1; i >= 0; i--) {
		if (_get_listed_path(open_files[i]).begins_with(p_folder.trim_suffix("/") + "/")) {
			_close_file(i);
		}
	}
}

void FileDataTreeDock::file_moved(const String &p_old_file, const String &p_new_file) {
	// As in FileDataTablesDock::file_moved(): the inspector or the Tables dock may have changed the path of the resource already.
	int moved = -1;
	int replaced = -1;
	for (int i = 0; i < (int)open_files.size(); i++) {
		const String path = _get_listed_path(open_files[i]);
		if (path == p_old_file || (path == p_new_file && open_files[i].listed_path == p_old_file)) {
			moved = i;
		} else if (path == p_new_file) {
			replaced = i;
		}
	}
	if (p_old_file.is_empty()) {
		return;
	}
	if (moved < 0) {
		if (replaced >= 0 && open_files[replaced].listed_path == p_new_file) {
			_close_file(replaced); // Overwritten by a file that is not listed here.
		}
		return;
	}
	open_files[moved].listed_path = p_new_file;
	open_files[moved].resource->set_path(p_new_file, true); // Also from the resource of an overwritten file.
	if (replaced >= 0) {
		_close_file(replaced); // Overwritten by the moved file.
	}
	_queue_update();
}

bool FileDataTreeDock::can_open_automatically(const Object *p_object) {
	const Resource *resource = Object::cast_to<Resource>(p_object);
	if (!resource) {
		return false;
	}
	// A nested file (INI, CFG, a JSON object) opens here; a file the Tables dock opens by itself (a list of records) opens
	// there. One rule decides: EditorDataDocument::can_open_automatically(). A file too large to read opens in the Tables
	// dock, which says so (#873).
	const Ref<Resource> file(const_cast<Resource *>(resource));
	return !EditorDataDocument::is_too_large(file) && FileDataTreeModel::is_tree_file(file) && !EditorDataDocument::can_open_automatically(file);
}

void FileDataTreeDock::edit(const Ref<Resource> &p_resource, const String &p_node) {
	if (p_resource.is_null()) {
		return;
	}
	int index = -1;
	for (int i = 0; i < (int)open_files.size(); i++) {
		if (open_files[i].resource == p_resource) {
			index = i;
			break;
		}
	}
	if (index < 0) {
		const Ref<EditorDataFormat> format = FileDataTreeModel::is_tree_file(p_resource) ? FileDataTreeModel::get_format_of(p_resource) : Ref<EditorDataFormat>();
		const Ref<EditorDataDocument> document = EditorDataDocument::get_for(p_resource);
		if (format.is_null() || document.is_null()) {
			return;
		}
		open_files.push_back(OpenFile());
		OpenFile &file = open_files[open_files.size() - 1];
		file.resource = p_resource;
		file.listed_path = p_resource->get_path();
		file.format = format;
		file.document = document;
		_sync(file);
		file.node = _get_default_node(file);
		// The layouts chosen for this file before, also in an earlier session (#810).
		const Dictionary remembered = DataTransferMemory::load_tree_layouts(_file_path_of(p_resource));
		for (const Variant &node : remembered.get_key_list()) {
			const String layout_path = remembered[node];
			const Ref<DataLayout> layout = ResourceLoader::exists(layout_path) ? ResourceLoader::load(layout_path) : Ref<Resource>();
			if (layout.is_valid()) {
				file.layouts[String(node)] = layout;
			}
		}
		p_resource->connect_changed(callable_mp(this, &FileDataTreeDock::_resource_changed));
		document->connect(SNAME("mode_changed"), callable_mp(this, &FileDataTreeDock::_document_changed).unbind(1));
		document->connect(SNAME("text_changed"), callable_mp(this, &FileDataTreeDock::_document_changed));
		document->connect(SNAME("unsaved_changed"), callable_mp(this, &FileDataTreeDock::_document_changed)); // "(*)" comes and goes (#810).
		document->connect(SNAME("flush_requested"), callable_mp(this, &FileDataTreeDock::_commit_cell_edit)); // Save takes an open cell edit.
		index = open_files.size() - 1;
	}
	current = index;
	OpenFile &opened = open_files[index];
	if (!p_node.is_empty()) {
		const PackedStringArray path = FileDataTreeModel::split_path(p_node);
		for (int i = 0; i < path.size(); i++) {
			opened.expanded.insert(FileDataTreeModel::join_path(_slice_path(path, i)));
		}
		opened.node = path;
	}
	message = String();
	_queue_update();
}

FileDataTreeDock::FileDataTreeDock() {
	singleton = this;
	set_name(TTRC("Tree"));
	set_icon_name("Tree");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_file_data_tree_bottom_panel", TTRC("Toggle Tree Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);
	set_custom_minimum_size(Size2(0, 320) * EDSCALE);
	set_process_shortcut_input(true);

	HSplitContainer *split = memnew(HSplitContainer);
	add_child(split);

	// Left: Files above Nodes.
	left_panel = memnew(PanelContainer);
	left_panel->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	split->add_child(left_panel);
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_theme_type_variation(SNAME("FileDataStack"));
	left_panel->add_child(left);

	VBoxContainer *files_pane = memnew(VBoxContainer);
	files_pane->set_theme_type_variation(SNAME("FileDataStack"));
	files_pane->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	left->add_child(files_pane);
	files_head = memnew(PanelContainer);
	files_pane->add_child(files_head);
	HBoxContainer *files_row = memnew(HBoxContainer);
	files_row->set_theme_type_variation(SNAME("FileDataToolRow"));
	files_head->add_child(files_row);
	files_head_label = memnew(Label(TTR("Files").to_upper()));
	files_head_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	files_row->add_child(files_head_label);
	files_filter = _make_filter(files_pane);
	files_filter->connect(SceneStringName(text_changed), callable_mp(this, &FileDataTreeDock::_filter_changed));
	files_tree = memnew(FileDataNameList(true));
	files_tree->connect("item_selected", callable_mp(this, &FileDataTreeDock::_file_selected));
	files_tree->connect("item_mouse_selected", callable_mp(this, &FileDataTreeDock::_file_mouse_selected));
	files_pane->add_child(files_tree);

	VBoxContainer *nodes_pane = memnew(VBoxContainer);
	nodes_pane->set_theme_type_variation(SNAME("FileDataStack"));
	nodes_pane->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	nodes_pane->set_stretch_ratio(2); // The tree of a file needs the room; the Files list holds a few names (#879).
	left->add_child(nodes_pane);
	nodes_head = memnew(PanelContainer);
	nodes_pane->add_child(nodes_head);
	HFlowContainer *nodes_row = memnew(HFlowContainer);
	nodes_row->set_theme_type_variation(SNAME("FileDataToolFlow"));
	nodes_head->add_child(nodes_row);
	nodes_head_label = memnew(Label(TTR("Nodes").to_upper()));
	nodes_head_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	nodes_row->add_child(nodes_head_label);
	node_add_button = _make_button(U"+", TTR("Add a node below the selected one."));
	node_add_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_node_action).bind(int(NODE_ADD)));
	nodes_row->add_child(node_add_button);
	node_duplicate_button = _make_button(TTR("Duplicate"), TTR("Copy the selected node next to itself."));
	node_duplicate_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_node_action).bind(int(NODE_DUPLICATE)));
	nodes_row->add_child(node_duplicate_button);
	node_rename_button = _make_button(TTR("Rename"), TTR("Rename the selected node."));
	node_rename_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_node_action).bind(int(NODE_RENAME)));
	nodes_row->add_child(node_rename_button);
	node_delete_button = _make_button(TTR("Delete"), TTR("Delete the selected node."));
	node_delete_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_node_action).bind(int(NODE_DELETE)));
	nodes_row->add_child(node_delete_button);
	node_up_button = _make_button(U"↑", TTR("Move the selected node up."));
	node_up_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_node_action).bind(int(NODE_MOVE_UP)));
	nodes_row->add_child(node_up_button);
	node_down_button = _make_button(U"↓", TTR("Move the selected node down."));
	node_down_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_node_action).bind(int(NODE_MOVE_DOWN)));
	nodes_row->add_child(node_down_button);
	nodes_filter = _make_filter(nodes_pane);
	nodes_filter->connect(SceneStringName(text_changed), callable_mp(this, &FileDataTreeDock::_filter_changed));
	nodes_tree = memnew(Tree);
	nodes_tree->set_columns(2);
	nodes_tree->set_hide_root(true);
	nodes_tree->set_column_expand(0, true);
	nodes_tree->set_column_expand(1, false);
	nodes_tree->set_column_custom_minimum_width(1, 40 * EDSCALE);
	nodes_tree->set_select_mode(Tree::SELECT_ROW);
	nodes_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	nodes_tree->set_custom_minimum_size(Size2(0, 90) * EDSCALE); // The Files list above keeps its rows in a low dock, the tree too.
	nodes_tree->connect("item_selected", callable_mp(this, &FileDataTreeDock::_node_selected));
	nodes_tree->connect("item_collapsed", callable_mp(this, &FileDataTreeDock::_node_collapsed));
	nodes_tree->connect("item_activated", callable_mp(this, &FileDataTreeDock::_node_activated));
	nodes_tree->connect("item_mouse_selected", callable_mp(this, &FileDataTreeDock::_node_mouse_selected));
	nodes_pane->add_child(nodes_tree);

	// Right: toolbar, path, attribute table, status; or the empty state.
	right_panel = memnew(PanelContainer);
	right_panel->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->add_child(right_panel);
	VBoxContainer *right = memnew(VBoxContainer);
	right->set_theme_type_variation(SNAME("FileDataStack"));
	right_panel->add_child(right);

	content_box = memnew(VBoxContainer);
	content_box->set_theme_type_variation(SNAME("FileDataStack"));
	content_box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	right->add_child(content_box);

	toolbar = memnew(PanelContainer);
	content_box->add_child(toolbar);
	HFlowContainer *tools = memnew(HFlowContainer);
	tools->set_theme_type_variation(SNAME("FileDataToolFlow"));
	toolbar->add_child(tools);
	mode_switch = memnew(FileDataModeSwitch);
	tools->add_child(mode_switch);
	tools->add_child(memnew(VSeparator));
	attribute_add_button = _make_button(String(U"+ ") + TTR("Attribute"), TTR("Add an attribute to the selected node."));
	attribute_add_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_attribute_action).bind(int(ATTRIBUTE_ADD)));
	tools->add_child(attribute_add_button);
	attribute_rename_button = _make_button(TTR("Rename"), TTR("Rename the selected attribute."));
	attribute_rename_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_attribute_action).bind(int(ATTRIBUTE_RENAME)));
	tools->add_child(attribute_rename_button);
	attribute_delete_button = _make_button(TTR("Delete"), TTR("Delete the selected attribute."));
	attribute_delete_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_attribute_action).bind(int(ATTRIBUTE_DELETE)));
	tools->add_child(attribute_delete_button);
	tools->add_child(memnew(VSeparator));
	undo_button = _make_button(U"↶", TTR("Undo"));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_undo));
	tools->add_child(undo_button);
	redo_button = _make_button(U"↷", TTR("Redo"));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTreeDock::_redo));
	tools->add_child(redo_button);
	tools->add_child(memnew(VSeparator));
	layout_button = memnew(MenuButton);
	layout_button->set_text(TTR("Layout: none") + String(U" \u25BE"));
	layout_button->set_tooltip_text(TTR("The DataLayout of the selected node. It gives the types of its attributes."));
	layout_button->set_flat(false);
	layout_button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	layout_button->get_popup()->add_radio_check_item(TTR("none"), 0);
	layout_button->get_popup()->set_item_checked(0, true);
	layout_button->get_popup()->add_item(TTR("Load DataLayout..."), 1);
	layout_button->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTreeDock::_layout_menu_id_pressed));
	tools->add_child(layout_button);

	// One toolbar row as in the Tables dock, the filter below it (#879).
	search_edit = _make_filter(content_box);
	search_edit->set_placeholder(TTR("Filter attributes"));
	search_edit->set_tooltip_text(TTR("Shows the attributes whose name or value contains the text. Enter goes to the next node that has it."));
	search_edit->connect(SceneStringName(text_changed), callable_mp(this, &FileDataTreeDock::_search_changed));
	search_edit->connect(SceneStringName(text_submitted), callable_mp(this, &FileDataTreeDock::_search_submitted));

	path_bar = memnew(PanelContainer);
	content_box->add_child(path_bar);
	path_label = memnew(Label);
	path_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	path_label->set_tooltip_text(TTR("The path of the selected node, written the way the file writes it."));
	path_bar->add_child(path_label);

	notice_bar = memnew(PanelContainer);
	content_box->add_child(notice_bar);
	notice_label = memnew(Label);
	notice_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	notice_bar->add_child(notice_label);

	attribute_tree = memnew(Tree);
	attribute_tree->set_columns(3);
	attribute_tree->set_hide_root(true);
	attribute_tree->set_column_titles_visible(true);
	attribute_tree->set_column_title(0, TTR("Name"));
	attribute_tree->set_column_title(1, TTR("Type"));
	attribute_tree->set_column_title(2, TTR("Value"));
	attribute_tree->set_column_title_alignment(0, HORIZONTAL_ALIGNMENT_LEFT);
	attribute_tree->set_column_title_alignment(1, HORIZONTAL_ALIGNMENT_LEFT);
	attribute_tree->set_column_title_alignment(2, HORIZONTAL_ALIGNMENT_LEFT);
	attribute_tree->set_column_expand_ratio(0, 3);
	attribute_tree->set_column_expand_ratio(1, 2);
	attribute_tree->set_column_expand_ratio(2, 2);
	attribute_tree->set_select_mode(Tree::SELECT_SINGLE);
	attribute_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	attribute_tree->connect("item_edited", callable_mp(this, &FileDataTreeDock::_attribute_edited));
	attribute_tree->connect("item_activated", callable_mp(this, &FileDataTreeDock::_attribute_activated));
	attribute_tree->connect("item_selected", callable_mp(this, &FileDataTreeDock::_update_state));
	attribute_tree->connect("item_mouse_selected", callable_mp(this, &FileDataTreeDock::_attribute_mouse_selected));
	content_box->add_child(attribute_tree);

	status_bar = memnew(PanelContainer);
	content_box->add_child(status_bar);
	HBoxContainer *status_row = memnew(HBoxContainer);
	status_bar->add_child(status_row);
	status_label = memnew(Label);
	status_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	status_row->add_child(status_label);
	lock_label = memnew(Label);
	lock_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	status_row->add_child(lock_label);

	empty_box = memnew(VBoxContainer);
	empty_box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	empty_box->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	right->add_child(empty_box);
	empty_label = memnew(Label);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_text(TTR("Select a JSON, INI, XML, YAML, TOML, TOON or RON file to see its tree."));
	empty_box->add_child(empty_label);

	// Menus and the name dialog.
	file_menu = memnew(PopupMenu);
	file_menu->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTreeDock::_file_menu_pressed));
	add_child(file_menu);
	node_menu = memnew(PopupMenu);
	node_menu->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTreeDock::_node_action));
	add_child(node_menu);
	attribute_menu = memnew(PopupMenu);
	attribute_menu->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTreeDock::_attribute_action));
	add_child(attribute_menu);
	type_menu = memnew(PopupMenu);
	type_menu->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTreeDock::_type_chosen));
	attribute_menu->add_child(type_menu);

	comment_dialog = memnew(ConfirmationDialog);
	comment_dialog->set_title(TTR("Comments Will Be Removed"));
	comment_dialog->set_ok_button_text(TTR("Edit Anyway"));
	comment_dialog->set_theme_type_variation(SNAME("FileDataDialog"));
	comment_dialog->connect(SceneStringName(confirmed), callable_mp(this, &FileDataTreeDock::_comment_loss_accepted));
	add_child(comment_dialog);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTR("Delete Node"));
	delete_dialog->set_ok_button_text(TTR("Delete"));
	delete_dialog->set_theme_type_variation(SNAME("FileDataDialog"));
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &FileDataTreeDock::_delete_node));
	add_child(delete_dialog);

	name_dialog = memnew(ConfirmationDialog);
	name_dialog->set_theme_type_variation(SNAME("FileDataDialog"));
	name_dialog->get_ok_button()->set_theme_type_variation(SNAME("FileDataPrimaryButton"));
	name_dialog->get_cancel_button()->set_theme_type_variation(SNAME("FileDataButton"));
	name_dialog->connect(SceneStringName(confirmed), callable_mp(this, &FileDataTreeDock::_name_confirmed));
	add_child(name_dialog);
	VBoxContainer *name_box = memnew(VBoxContainer);
	name_box->set_theme_type_variation(SNAME("FileDataDialogBody"));
	name_dialog->add_child(name_box);
	HBoxContainer *name_row = memnew(HBoxContainer);
	name_box->add_child(name_row);
	Label *name_label = memnew(Label(TTR("Name")));
	name_label->set_custom_minimum_size(Size2(80, 0) * EDSCALE);
	name_row->add_child(name_label);
	name_edit = memnew(LineEdit);
	name_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	name_edit->connect(SceneStringName(text_changed), callable_mp(this, &FileDataTreeDock::_name_text_changed));
	name_dialog->register_text_enter(name_edit);
	name_row->add_child(name_edit);
	name_row->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	HBoxContainer *type_row = memnew(HBoxContainer);
	name_box->add_child(type_row);
	Label *type_label = memnew(Label(TTR("Type")));
	type_label->set_custom_minimum_size(Size2(80, 0) * EDSCALE);
	type_row->add_child(type_label);
	name_type = memnew(OptionButton);
	name_type->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	type_row->add_child(name_type);
	name_message = memnew(Label);
	name_box->add_child(name_message);

	_update_state();
}

FileDataTreeDock::~FileDataTreeDock() {
	for (const OpenFile &file : open_files) {
		file.resource->disconnect_changed(callable_mp(this, &FileDataTreeDock::_resource_changed));
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

// FileDataTreeDockPlugin

void FileDataTreeDockPlugin::edit(Object *p_object) {
	Resource *resource = Object::cast_to<Resource>(p_object);
	if (resource) {
		dock->edit(Ref<Resource>(resource));
		if (FileDataTablesDock::get_singleton()) {
			FileDataTablesDock::get_singleton()->show_opened_elsewhere(Ref<Resource>(resource)); // Bug 23: never the previous file.
		}
	}
}

bool FileDataTreeDockPlugin::handles(Object *p_object) const {
	return FileDataTreeDock::can_open_automatically(p_object);
}

void FileDataTreeDockPlugin::make_visible(bool p_visible) {
	// Opens only: the open files stay in the list while other objects are edited.
	if (p_visible) {
		dock->make_visible();
	}
}

FileDataTreeDockPlugin::FileDataTreeDockPlugin() {
	dock = memnew(FileDataTreeDock);
	EditorDockManager::get_singleton()->add_dock(dock);
	dock->close();
}
