/**************************************************************************/
/*  sqlite_serializer.h                                                   */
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

#include "sqlite_database.h"
#include "sqlite_options.h"

#include "core/io/data_result.h"
#include "core/object/object.h"
#include "scene/main/load_request.h"

// Typed arrays, typed dictionaries, objects and records into a table of an SQLiteDatabase and back (#820, #861, #862). Static:
// the type comes from the call, never from the table. The caller opens the database; the table name is the argument. A list
// of objects inside a record is its own table `<table>.<variable>` with a `parent` column, an object inside is spread into
// columns (`reward.gold`), a value with parts gets one column per part (`grid_size.x`). One write runs in one SAVEPOINT and
// replaces the rows of the table and of its inner tables. The `request_` calls start a data job of `LoadRequest` (#919) in a
// transaction of its own: every other call on the database is busy until that is committed or rolled back.
class SQLiteSerializer : public Object {
	GDCLASS(SQLiteSerializer, Object);

	SQLiteSerializer() = delete;

protected:
	static void _bind_methods();

public:
	static Error serialize_to_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_value, const Ref<SQLiteOptions> &p_options = Ref<SQLiteOptions>());
	static Ref<DataResult> try_serialize_to_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_value, const Ref<SQLiteOptions> &p_options = Ref<SQLiteOptions>());
	static Ref<LoadRequest> request_serialize_to_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_value, const Ref<SQLiteOptions> &p_options = Ref<SQLiteOptions>());

	// C++: the declared type of a column (#861): `INTEGER`, `REAL`, `TEXT`, `BLOB`, or `<AFFINITY> <type name>`. A list type
	// whose `TEXT <name>` would not get TEXT affinity is `TEXT array`.
	static String get_declared_type(Variant::Type p_type, DataLayoutColumn::ColumnKind p_kind, bool p_part, const DataMapper::Settings &p_settings);
};

class SQLiteDeserializer : public Object {
	GDCLASS(SQLiteDeserializer, Object);

	SQLiteDeserializer() = delete;

protected:
	static void _bind_methods();

public:
	static Variant deserialize_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_type, const Ref<SQLiteOptions> &p_options = Ref<SQLiteOptions>());
	static Error deserialize_table_into(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_target, const Ref<SQLiteOptions> &p_options = Ref<SQLiteOptions>());
	static Ref<DataResult> try_deserialize_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_type, const Ref<SQLiteOptions> &p_options = Ref<SQLiteOptions>());
	static Ref<DataResult> try_deserialize_table_into(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_target, const Ref<SQLiteOptions> &p_options = Ref<SQLiteOptions>());
	static Ref<LoadRequest> request_deserialize_table_into(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_target, const Ref<SQLiteOptions> &p_options = Ref<SQLiteOptions>());
};
