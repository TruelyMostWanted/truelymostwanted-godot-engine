/**************************************************************************/
/*  ron_forms.h                                                           */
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

#include "ron_names.h"
#include "ron_options.h"

#include "core/io/data_mapper.h"

// How the variables of own classes look in RON (#3192): enums, vectors, colors and optional values in the form Rust has for them.
// A typed variable takes a value only when the save can write it back, else it is an error with the way out. One object per call
// of the mapper. Internal, not bound.
class RONForms : public DataMapper::ValueForms {
	uint32_t extensions = 0;
	RONOptions::VectorStyle vector_form = RONOptions::VECTOR_FORM_TUPLE;
	DataMapperOptions::NameStyle enum_case = DataMapperOptions::NAME_CASE_PASCAL;
	DataMapperOptions::EnumStyle enum_form = DataMapperOptions::ENUM_FORM_NAME;
	DataMapperOptions::ColorStyle color_form = DataMapperOptions::COLOR_FORM_HEX;
	DataMapperOptions::NameStyle name_case = DataMapperOptions::NAME_CASE_SNAKE;
	RONNames names;
	String unnamed_vector; // The error of the first vector with fields, if explicit_struct_names were on.
	bool is_whole_value = false;

	bool _write_parts(const Dictionary &p_parts, bool p_single, Variant &r_value, String &r_error);
	void _read_parts(Variant &r_value, const Variant &p_default, String &r_error) const;
	void _read_color(Variant &r_value, String &r_error) const;
	void _read_enum(Variant &r_value, const Variable &p_variable, String &r_error) const;
	void _read_flags(Variant &r_value, const Variable &p_variable, String &r_error) const;
	void _read_option(Variant &r_value, const Variable &p_variable, String &r_error) const;
	void _read_variable(Variant &r_value, const Variable &p_variable, String &r_error) const;

public:
	virtual bool write_value(Variant &r_value, const Variable &p_variable, String &r_error) override;
	virtual void write_list(const Array &p_values, const String &p_path) override { names.add_list(p_values, p_path); }
	virtual void write_object(const Object *p_object, const String &p_path, Dictionary &r_fields) override { names.add_object(p_object, p_path, r_fields); }
	virtual void read_value(Variant &r_value, const Variable &p_variable, String &r_error) override;
	virtual void read_object(Object *p_object, const Dictionary &p_values, const Dictionary &p_unknown, String &r_error) override;

	const RONNames &get_names() const { return names; }
	const String &get_unnamed_vector() const { return unnamed_vector; }

	// The next value read is the whole text, not a variable: an error then says what the call can do.
	void expect_whole_value() { is_whole_value = true; }

	// `p_extensions`: when saving, what the top of the text switches on.
	RONForms(const Ref<RONOptions> &p_options, uint32_t p_extensions);
};
