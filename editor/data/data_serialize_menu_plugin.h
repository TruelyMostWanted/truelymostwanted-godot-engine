/**************************************************************************/
/*  data_serialize_menu_plugin.h                                          */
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

#include "editor/data/data_transfer_request.h"
#include "editor/inspector/editor_context_menu_plugin.h"

class DataDeserializeFromDialog;
class DataSerializeAsDialog;
class PopupMenu;

// The entries Serialize As, Deserialize From... and Save In SQLite Database (#868, `array-menu.png`, `resource-menu.png`): right-click
// a property in the Inspector, a resource file in the FileSystem dock, a node in the Scene dock, and the resource menu of the
// Inspector dock (InspectorDock builds that one with the same helpers). The formats come from DataSerializeBackend, in the order
// JSON, YAML, TOML, XML, INI, CSV, Binary Layout; a module that is switched off does not show.
class DataSerializeMenuPlugin : public EditorContextMenuPlugin {
	GDCLASS(DataSerializeMenuPlugin, EditorContextMenuPlugin);

public:
	enum SQLiteAction {
		SQLITE_CREATE_TABLE,
		SQLITE_INSERT_INTO_TABLE,
	};

private:
	static inline DataSerializeMenuPlugin *singleton = nullptr;
	static inline Vector<Ref<DataSerializeMenuPlugin>> plugins;
	// The SQLite module sets it (Callable(kind, target ObjectID, property, SQLiteAction)); without it the entry does not show.
	static inline Callable sqlite_handler;

	// Shared by the three instances (one per slot).
	static inline DataSerializeAsDialog *serialize_dialog = nullptr;
	static inline DataDeserializeFromDialog *deserialize_dialog = nullptr;

	void _ensure_dialogs();
	void _format_pressed(int p_index, const Dictionary &p_target);
	void _sqlite_pressed(int p_index, const Dictionary &p_target);
	void _deserialize(const Dictionary &p_target);
	void _deserialize_item(const Variant &p_data, const Dictionary &p_target);
	void _file_moved(const String &p_old, const String &p_new);
	// The target of a menu: kind, object, property. Empty if the data does not fit (no Array, Dictionary or resource).
	static Dictionary _target_from_property(Object *p_object, const StringName &p_property);
	static Dictionary _target_for_resource(Object *p_resource);
	static Dictionary _target_for_node(Object *p_node);
	static DataTransferRequest _make_request(const Dictionary &p_target);
	void _add_entries(const Dictionary &p_target);

protected:
	static void _bind_methods();

public:
	static DataSerializeMenuPlugin *get_singleton() { return singleton; }
	// Registers the plugin in the three slots and listens to the moves of the FileSystem dock.
	static void create();
	static void cleanup();
	// For scripted checks (`action`: serialize with `argument` = format name, deserialize with `argument` = file, sqlite_create,
	// sqlite_insert). `p_property` empty: a Node is a node tree, any other Object a resource.
	static void open(const String &p_action, Object *p_object, const StringName &p_property, const String &p_argument);
	static void set_sqlite_handler(const Callable &p_handler) { sqlite_handler = p_handler; }

	// The submenus (ids are the index of the format), for the resource menu of the Inspector dock.
	PopupMenu *create_format_menu(const Dictionary &p_target);
	PopupMenu *create_sqlite_menu(const Dictionary &p_target);
	void serialize_resource(Object *p_resource, int p_format_index);
	void deserialize_resource(Object *p_resource);
	void save_resource_in_sqlite(Object *p_resource, int p_action);
	static bool has_sqlite() { return sqlite_handler.is_valid(); }

	virtual void get_options(const OptionsData &p_data) override;

	~DataSerializeMenuPlugin();
};
