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

#include "open_street_map.h"
#include "open_street_map_2d.h"
#include "open_street_map_style.h"
#include "open_street_map_style_rule.h"
#include "osm_deserializer.h"
#include "osm_options.h"

#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "core/io/resource_importer.h"
#include "editor/editor_node.h"
#include "editor/open_street_map_editor_plugin.h"
#include "editor/plugins/editor_plugin.h"
#include "editor/resource_importer_osm.h"

static void _editor_init() {
	Ref<ResourceImporterOSM> importer;
	importer.instantiate();
	ResourceFormatImporter::get_singleton()->add_importer(importer);
}
#endif // TOOLS_ENABLED

void initialize_open_street_map_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_CLASS(ResourceImporterOSM);
		EditorNode::add_init_callback(_editor_init);
		EditorPlugins::add_by_type<OpenStreetMapEditorPlugin>();
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	GDREGISTER_CLASS(OpenStreetMap);
	GDREGISTER_CLASS(OpenStreetMap2D);
	GDREGISTER_CLASS(OpenStreetMapStyle);
	GDREGISTER_CLASS(OpenStreetMapStyleRule);
	GDREGISTER_ABSTRACT_CLASS(OSMDeserializer);
	GDREGISTER_CLASS(OSMOptions);
}

void uninitialize_open_street_map_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	OpenStreetMap2D::free_default_style();
}
