/**************************************************************************/
/*  data_transfer_request.h                                               */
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

#include "core/io/resource.h"
#include "core/object/object_id.h"
#include "core/variant/dictionary.h"
#include "scene/main/node_records.h"

// What one Serialize As or Deserialize From works on (#867, frozen data model): the target, the two checkboxes, the options, and
// the memory of the dialog in `.godot/`. One request per open dialog; editor only.
struct DataTransferRequest {
	enum TargetKind {
		TARGET_COLLECTION, // An Array or Dictionary property of `target`.
		TARGET_RESOURCE, // `target` is the resource.
		TARGET_NODE_TREE, // `target` is the node.
	};

	TargetKind target_kind = TARGET_COLLECTION;
	ObjectID target;
	StringName property;
	bool write_data = true;
	bool write_layout = true;
	bool use_project_defaults = true;
	Ref<Resource> options;
	Ref<Resource> binary_layout;
	NodeRecords::Scope scope = NodeRecords::SCOPE_SELF_AND_DESCENDANTS;
	String list_name;

	Object *get_holder() const;
	// The value that is written: the Array or Dictionary, or the resource; null for a node tree (the dialog collects its records).
	Variant get_value() const;
	// The file the target comes from (`items.tres`, the scene of a node), and the member (`Entries`, the node name).
	String get_origin() const;
	String get_member() const;
	// The name of the target in lower case: the property, the resource file, the node.
	String get_target_name() const;
};

// The dialog memory in the project metadata (`.godot/`), section `data_transfer`: per format and per written file.
class DataTransferMemory {
public:
	static constexpr const char *SECTION = "data_transfer";
	static constexpr int MAX_FILES = 256;

	static Dictionary load_format(const String &p_format);
	static void store_format(const String &p_format, const Dictionary &p_memory);
	static Dictionary load_file(const String &p_path, const String &p_format);
	static void store_file(const String &p_path, const String &p_format, Dictionary p_memory);

	// The options as plain values (scalar properties and `mapping`), and back; unknown keys are skipped.
	static Dictionary options_to_dict(const Ref<Resource> &p_options);
	static void options_from_dict(const Ref<Resource> &p_options, const Dictionary &p_values);

	// FileSystemDock moved a file or folder: the keys, `last_dir` and `layout` with the old prefix get the new one.
	static void paths_moved(const String &p_old, const String &p_new);
	// The newest format that remembers `p_path`, or an empty string.
	static String find_format_for_file(const String &p_path);

	// The DataLayouts the Tree dock uses for the nodes of a data file (#824): join_path() of a node -> layout file.
	// Kept under the entry TREE_DOCK of the file, which is no format.
	static constexpr const char *TREE_DOCK = "Tree dock";
	static Dictionary load_tree_layouts(const String &p_path);
	static void store_tree_layouts(const String &p_path, const Dictionary &p_layouts);
};
