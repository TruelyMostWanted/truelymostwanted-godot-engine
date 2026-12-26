/**************************************************************************/
/*  resource_importer_osm.cpp                                             */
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

#include "resource_importer_osm.h"

#include "../osm_deserializer.h"

#include "core/io/resource_saver.h"

void ResourceImporterOSM::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("osm");
	p_extensions->push_back("pbf");
}

void ResourceImporterOSM::get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset) const {
	const Ref<OSMOptions> defaults = memnew(OSMOptions);
	r_options->push_back(ImportOption(PropertyInfo(Variant::FLOAT, "center_latitude", PROPERTY_HINT_RANGE, U"-85,85,0.000001,suffix:°"), defaults->get_center_latitude()));
	r_options->push_back(ImportOption(PropertyInfo(Variant::FLOAT, "center_longitude", PROPERTY_HINT_RANGE, U"-180,180,0.000001,suffix:°"), defaults->get_center_longitude()));
	r_options->push_back(ImportOption(PropertyInfo(Variant::VECTOR2, "size", PROPERTY_HINT_NONE, "suffix:m"), defaults->get_size()));
	r_options->push_back(ImportOption(PropertyInfo(Variant::INT, "max_points", PROPERTY_HINT_RANGE, "1,20000000,1,or_greater"), defaults->get_max_points()));
}

Error ResourceImporterOSM::import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata) {
	Ref<OSMOptions> options;
	options.instantiate();
	options->set_center_latitude(p_options["center_latitude"]);
	options->set_center_longitude(p_options["center_longitude"]);
	options->set_size(p_options["size"]);
	options->set_max_points(p_options["max_points"]);

	const Ref<DataResult> result = OSMDeserializer::try_deserialize_from_file(p_source_file, options);
	if (result->get_error() == ERR_OUT_OF_MEMORY) {
		ERR_FAIL_V_MSG(ERR_OUT_OF_MEMORY, vformat("%s: The map has more than %d points. Set \"Size\" in the import dock to read only a part, for example 2000 x 2000 meters.", p_source_file, options->get_max_points()));
	}
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), result->get_error_message());
	for (const String &warning : result->get_warnings()) {
		WARN_PRINT(warning);
	}
	return ResourceSaver::save(result->get_value(), p_save_path + ".res", ResourceSaver::FLAG_COMPRESS);
}
