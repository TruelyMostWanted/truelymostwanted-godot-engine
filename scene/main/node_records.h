/**************************************************************************/
/*  node_records.h                                                        */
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

#include "core/io/data_mapper.h"
#include "core/io/data_mapper_options.h"
#include "core/io/data_result.h"
#include "core/io/property_selection.h"
#include "core/object/object.h"
#include "core/variant/typed_array.h"

class Node;

// The nodes of a scene as records (#838, contract #835): one Dictionary per node with `node_path` (relative to the serialized
// node), `type`, `script` and the chosen variables as plain values of DataMapper. Children are records of their own, never
// nested. Static calls only, no state; no format is included here. Also implements the node hooks of DataMapper.
class NodeRecords : public Object {
	GDCLASS(NodeRecords, Object);

public:
	enum Scope {
		SCOPE_CHILDREN,
		SCOPE_DESCENDANTS,
		SCOPE_SELF_AND_CHILDREN,
		SCOPE_SELF_AND_DESCENDANTS,
	};

	// One variable apply() would set; the editor turns a list of them into one undo action.
	struct Change {
		ObjectID object;
		StringName property;
		Variant old_value;
		Variant new_value;
	};

protected:
	static void _bind_methods();

public:
	static TypedArray<Dictionary> collect(Node *p_node, const Ref<PropertySelection> &p_selection = Ref<PropertySelection>(), Scope p_scope = SCOPE_SELF_AND_DESCENDANTS, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>());
	static Ref<DataResult> apply(Node *p_node, const Array &p_records, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>());

	// C++ only. `r_result` may be null; on failure it holds the error and the returned list is empty.
	static TypedArray<Dictionary> collect(Node *p_node, const Ref<PropertySelection> &p_selection, Scope p_scope, const Ref<DataMapperOptions> &p_options, DataResult *r_result);
	// The changes apply() makes, without making them. A change whose old and new value are equal is left out. The value of
	// `r_result` is the number of rows whose node was found and whose type matched.
	static Vector<Change> plan_apply(Node *p_node, const Array &p_records, const DataMapper::Settings &p_settings, DataResult *r_result);
	// The settings of a call: the options, else the Project Settings; `p_selection` wins over the selection of the options.
	static DataMapper::Settings make_settings(const Ref<DataMapperOptions> &p_options, const Ref<PropertySelection> &p_selection);

	// The DataMapper hooks: a node variable as a path from the anchor of the holder, and back (Values-And-Rules, "Paths").
	static String node_to_path(Object *p_holder, Object *p_node);
	static Object *path_to_node(Object *p_holder, const String &p_path);
	static void register_hooks();
	static void unregister_hooks();
};

VARIANT_ENUM_CAST(NodeRecords::Scope);
