/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "xml_options.h"
#include "xml_reader.h"
#include "xml_serializer.h"
#include "xml_writer.h"

#include "core/io/text_values.h"
#include "core/io/xml_format.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/data/editor_data_formats.h"
#include "editor/xml_editor_format.h"
#endif // TOOLS_ENABLED

// The values of XML are the element tree of an XML document (name, attributes, children, text).
static Error _write_xml_values(const Variant &p_values, const String &p_indent, String &r_text, String &r_error) {
	if (p_values.get_type() != Variant::DICTIONARY) {
		r_error = "The values of an XML file must be a Dictionary.";
		return ERR_INVALID_DATA;
	}
	return XML::write_text(p_values, Ref<SerializerOptions>(), Ref<XML>(), r_text, r_error);
}

static Error _read_xml_values(const String &p_text, Variant &r_values, String &r_error) {
	Dictionary data;
	int line = 0;
	if (XML::parse_text(p_text, data, r_error, line) != OK) {
		r_error = vformat("line %d: %s", line, r_error);
		return ERR_PARSE_ERROR;
	}
	r_values = data;
	return OK;
}

void initialize_xml_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(XMLEditorFormat);
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->register_format(Ref<XMLEditorFormat>(memnew(XMLEditorFormat)));
		}
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	XMLOptions::register_settings();

	GDREGISTER_CLASS(XMLOptions);
	GDREGISTER_CLASS(XMLReader);
	GDREGISTER_CLASS(XMLWriter);
	GDREGISTER_ABSTRACT_CLASS(XMLSerializer);
	GDREGISTER_ABSTRACT_CLASS(XMLDeserializer);

	TextValues::register_format(TextValues::FORMAT_XML, &_write_xml_values, &_read_xml_values);
}

void uninitialize_xml_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->unregister_format("XML");
		}
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	TextValues::unregister_format(TextValues::FORMAT_XML);
	XMLOptions::unregister_settings();
}
