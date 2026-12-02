/**************************************************************************/
/*  command.h                                                             */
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
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"

// A command of the CommandServer: a name, the callable it runs and its typed parameters. Created by CommandServer.add_command().
class Command : public RefCounted {
	GDCLASS(Command, RefCounted);

public:
	enum Flags {
		COMMAND_CHEAT = 1,
		COMMAND_HIDDEN = 2,
	};

	struct Parameter {
		String name;
		Variant::Type type = Variant::NIL;
		bool has_default = false;
		Variant default_value;
		String hint;
	};

	// Filled by the server before the command is shared; read only afterwards.
	String name;
	Callable callable;
	String description;
	BitField<Flags> flags = {};
	LocalVector<Parameter> parameters;
	// No parameter info (lambda, callable_mp): every token is passed as a String; -1 accepts any count.
	bool untyped = false;
	int untyped_count = -1;

protected:
	static void _bind_methods();

public:
	static String type_name(Variant::Type p_type);

	String get_name() const { return name; }
	Callable get_callable() const { return callable; }
	String get_description() const { return description; }
	int64_t get_flags() const { return int64_t(flags); }
	Array get_parameters() const;
	String get_usage() const;
};

VARIANT_BITFIELD_CAST(Command::Flags);
