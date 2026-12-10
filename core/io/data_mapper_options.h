/**************************************************************************/
/*  data_mapper_options.h                                                 */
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

#include "core/io/property_selection.h"
#include "core/io/resource.h"
#include "core/variant/binder_common.h"

// How objects become plain values in every data format: enum form, color form, name case, selection (#829).
// Every format options object holds one as `mapping`. `new()` has the engine defaults; the Project Settings
// `data_files/mapping/...` apply to calls without options and to create_from_project_settings().
class DataMapperOptions : public Resource {
	GDCLASS(DataMapperOptions, Resource);

public:
	enum EnumStyle {
		ENUM_FORM_NAME,
		ENUM_FORM_NUMBER,
	};

	enum ColorStyle {
		COLOR_FORM_HEX,
		COLOR_FORM_PARTS,
	};

	enum NameStyle {
		NAME_CASE_SNAKE,
		NAME_CASE_AS_DECLARED,
		NAME_CASE_CAMEL,
		NAME_CASE_PASCAL,
	};

	static constexpr const char *SETTING_ENUM_FORM = "data_files/mapping/enum_form";
	static constexpr const char *SETTING_COLOR_FORM = "data_files/mapping/color_form";
	static constexpr const char *SETTING_NAME_CASE = "data_files/mapping/name_case";

private:
	EnumStyle enum_form = ENUM_FORM_NAME;
	ColorStyle color_form = COLOR_FORM_HEX;
	NameStyle name_case = NAME_CASE_SNAKE;
	Ref<PropertySelection> selection;

protected:
	static void _bind_methods();

public:
	static void register_settings();
	static Ref<DataMapperOptions> create_from_project_settings();

	void set_enum_form(EnumStyle p_form);
	EnumStyle get_enum_form() const;

	void set_color_form(ColorStyle p_form);
	ColorStyle get_color_form() const;

	void set_name_case(NameStyle p_case);
	NameStyle get_name_case() const;

	void set_selection(const Ref<PropertySelection> &p_selection);
	Ref<PropertySelection> get_selection() const;
};

VARIANT_ENUM_CAST(DataMapperOptions::EnumStyle);
VARIANT_ENUM_CAST(DataMapperOptions::ColorStyle);
VARIANT_ENUM_CAST(DataMapperOptions::NameStyle);
