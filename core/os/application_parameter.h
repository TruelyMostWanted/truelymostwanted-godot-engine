/**************************************************************************/
/*  application_parameter.h                                               */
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

#include "core/object/ref_counted.h"
#include "core/variant/binder_common.h"

// One parameter that the game was started with. Only the ApplicationParameterServer fills it, so it never changes afterwards.
class ApplicationParameter : public RefCounted {
	GDCLASS(ApplicationParameter, RefCounted);

	friend class ApplicationParameterServer;

public:
	enum ParameterKind {
		KIND_GAME = 1,
		KIND_ENGINE = 2,
		KIND_EDITOR = 4,
		KIND_ALL = KIND_GAME | KIND_ENGINE | KIND_EDITOR,
	};

private:
	enum ValueForm {
		VALUE_FORM_NONE,
		VALUE_FORM_EQUALS, // `--level=2`
		VALUE_FORM_NEXT_WORD, // `--level 2`, and a word without a name.
	};

	String name; // Without dashes, the long name for the engine. Empty for a word without a name.
	String typed_name; // As it was typed, such as `-v`.
	String value;
	ParameterKind kind = KIND_GAME;
	ValueForm value_form = VALUE_FORM_NONE;
	bool after_separator = false; // Stands after `--` or `++`.

protected:
	static void _bind_methods();

	virtual String _to_string() override;

public:
	String get_name() const { return name; }
	String get_value() const { return value; }
	ParameterKind get_kind() const { return kind; }
	bool has_value() const { return value_form != VALUE_FORM_NONE; }
};

VARIANT_BITFIELD_CAST(ApplicationParameter::ParameterKind);
