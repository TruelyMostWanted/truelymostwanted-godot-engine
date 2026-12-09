/**************************************************************************/
/*  statistics.h                                                          */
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
#include "core/io/resource.h"
#include "core/variant/typed_array.h"
#include "scene/resources/statistic.h"

// The statistic definitions of a game or a community pack (#659), as a resource file (`.tres`) or as `statistics.json`
// (`id`, `priority`, `entries` with the property names of Statistic). `StatisticsServer` loads them; the ids of a resource
// with an `id` get it as a prefix (`meatpack/kills`), the game resource has none.
class Statistics : public Resource {
	GDCLASS(Statistics, Resource);

	StringName id;
	int priority = 0;
	TypedArray<Statistic> entries;

protected:
	static void _bind_methods();

public:
	void set_id(const StringName &p_id);
	StringName get_id() const { return id; }
	void set_priority(int p_priority);
	int get_priority() const { return priority; }
	void set_entries(const TypedArray<Statistic> &p_entries);
	TypedArray<Statistic> get_entries() const { return entries; }

	// `<id>/<p_local_id>`, or `p_local_id` for a resource without id.
	StringName get_prefixed_id(const StringName &p_local_id) const;

	// Replaces the content with the JSON text of a statistics.json.
	Error parse_json(const String &p_text);
	String to_json() const;

	// The entries as a table, one row per statistic (columns id, display_name, description, value_type "int" or "float",
	// default_value, min_value, max_value, step, increment_only); an open limit has no cell. `id` and `priority` of the
	// resource are not part of the table.
	Ref<DataTable> to_data_table() const;
	// Replaces the entries by the rows of the table. A row with an id of an existing entry updates that entry; a row
	// without id is skipped. ERR_INVALID_DATA (nothing changed) for a missing `id` column, a double id or an unknown value_type.
	Error set_from_data_table(const Ref<DataTable> &p_table);
};
