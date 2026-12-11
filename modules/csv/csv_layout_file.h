/**************************************************************************/
/*  csv_layout_file.h                                                     */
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

#include "csv_options.h"

#include "core/io/data_layout.h"
#include "core/io/data_result.h"

// Saves and loads the layout file of a CSV table (#833): `<name>_data_layout.csv` next to the data, one per table
// (`items.csv` -> `items_data_layout.csv`, `items.effects.csv` -> `items.effects_data_layout.csv`). The file is a CSV of the
// columns of the layout: name, type, kind, enum_names, object_class. Always written with enum names and snake_case names.
// C++ only: the docks and the deserializer use it.
namespace CSVLayoutFile {
String get_path(const String &p_data_path);
bool exists(const String &p_data_path);
// The value of the result is the DataLayout.
Ref<DataResult> load(const String &p_data_path);
Error save(const String &p_data_path, const Ref<DataLayout> &p_layout, String *r_message = nullptr);
} //namespace CSVLayoutFile
