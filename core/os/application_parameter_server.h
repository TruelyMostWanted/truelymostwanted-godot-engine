/**************************************************************************/
/*  application_parameter_server.h                                        */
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

#include "core/object/object.h"
#include "core/os/application_parameter.h"
#include "core/templates/list.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

// Knows every parameter that the game was started with, also those the engine used itself.
class ApplicationParameterServer : public Object {
	GDCLASS(ApplicationParameterServer, Object);

	static ApplicationParameterServer *singleton;

	// Filled once in Main::setup(), before any script or thread can ask. Read only from then on, so it needs no lock.
	LocalVector<Ref<ApplicationParameter>> parameters;
	String start_folder; // For a relative `--path` or `project.godot`.

	static Ref<ApplicationParameter> _create_parameter(const String &p_name, const String &p_typed_name, ApplicationParameter::ParameterKind p_kind, bool p_after_separator);
	static void _set_value(const Ref<ApplicationParameter> &p_parameter, const String &p_value, ApplicationParameter::ValueForm p_form);

	static bool _has_name(const Ref<ApplicationParameter> &p_parameter, const String &p_name);
	Ref<ApplicationParameter> _find_last(const String &p_name, BitField<ApplicationParameter::ParameterKind> p_kinds) const;

	static bool _is_hidden(const Ref<ApplicationParameter> &p_parameter, const PackedStringArray &p_hidden_names);
	static PackedStringArray _format(const LocalVector<Ref<ApplicationParameter>> &p_parameters, BitField<ApplicationParameter::ParameterKind> p_kinds, const String &p_start_folder, bool p_is_line, const PackedStringArray &p_hidden_names);

protected:
	static void _bind_methods();

public:
	static ApplicationParameterServer *get_singleton() { return singleton; }

	// Splits the words of a command line into parameters, in their order. It has no state: the editor calls it for a game that does not run yet.
	static void parse(const List<String> &p_words, LocalVector<Ref<ApplicationParameter>> &r_parameters);
	// The opposite of `parse()`. With `p_start_folder`, a relative `--path` or `project.godot` becomes a full one.
	static PackedStringArray format_arguments(const LocalVector<Ref<ApplicationParameter>> &p_parameters, BitField<ApplicationParameter::ParameterKind> p_kinds, const String &p_start_folder = String());
	static String format_command_line(const LocalVector<Ref<ApplicationParameter>> &p_parameters, BitField<ApplicationParameter::ParameterKind> p_kinds, const PackedStringArray &p_hidden_names = PackedStringArray(), const String &p_start_folder = String());
	// One line for the shell of this system. It shows every word, also the secret ones that `format_command_line()` hides.
	static String join_command_line(const PackedStringArray &p_words);
	// Puts quotes around a word if a program needs them to get it back as one. A whole line for cmd.exe needs more: `join_command_line()`.
	static String quote_word(const String &p_word);
	// Takes the words of this start as the system passed them, without the program.
	void set_start(const List<String> &p_words, const String &p_start_folder);

	Ref<ApplicationParameter> get_parameter(const String &p_name, BitField<ApplicationParameter::ParameterKind> p_kinds = ApplicationParameter::KIND_ALL) const;
	TypedArray<ApplicationParameter> get_parameters(BitField<ApplicationParameter::ParameterKind> p_kinds = ApplicationParameter::KIND_ALL) const;
	bool has_parameter(const String &p_name, BitField<ApplicationParameter::ParameterKind> p_kinds = ApplicationParameter::KIND_ALL) const;
	Variant get_value(const String &p_name, const Variant &p_default_value = Variant(), BitField<ApplicationParameter::ParameterKind> p_kinds = ApplicationParameter::KIND_ALL) const;
	PackedStringArray get_values(const String &p_name, BitField<ApplicationParameter::ParameterKind> p_kinds = ApplicationParameter::KIND_ALL) const;

	PackedStringArray to_arguments(BitField<ApplicationParameter::ParameterKind> p_kinds = ApplicationParameter::ParameterKind(ApplicationParameter::KIND_GAME | ApplicationParameter::KIND_ENGINE)) const;
	String to_command_line(BitField<ApplicationParameter::ParameterKind> p_kinds = ApplicationParameter::ParameterKind(ApplicationParameter::KIND_GAME | ApplicationParameter::KIND_ENGINE), const PackedStringArray &p_hidden_names = PackedStringArray()) const;

	ApplicationParameterServer();
	~ApplicationParameterServer();
};
