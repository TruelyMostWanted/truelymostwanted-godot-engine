/**************************************************************************/
/*  resource_importer_animated_image_texture.cpp                          */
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

#include "resource_importer_animated_image_texture.h"

#include "../animated_image_png_reader.h"
#include "../animated_image_texture.h"

#include "core/io/resource_saver.h"

void ResourceImporterAnimatedImageTexture::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("gif");
	p_extensions->push_back("apng");
	p_extensions->push_back("png");
}

float ResourceImporterAnimatedImageTexture::get_priority_for_file(const String &p_path) const {
	// Above the normal texture (1.0) for an animation, below it for a still PNG.
	const bool is_still = p_path.get_extension().nocasecmp_to("png") == 0 && !AnimatedImagePNGReader::has_animation(p_path);
	return is_still ? 0.5f : 2.0f;
}

void ResourceImporterAnimatedImageTexture::get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset) const {
	// The names, hints and defaults of the class.
	r_options->push_back(ImportOption(PropertyInfo(Variant::INT, "loop_mode", PROPERTY_HINT_ENUM, "From File,Forever,Once"), AnimatedImageTexture::LOOP_FROM_FILE));
	r_options->push_back(ImportOption(PropertyInfo(Variant::FLOAT, "speed_scale", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater,hide_control"), 1.0));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING_NAME, "clock"), SNAME("game")));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "mipmaps"), false));
}

Error ResourceImporterAnimatedImageTexture::import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata) {
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_file(p_source_file);
	if (animated_image.is_null()) {
		return ERR_FILE_CORRUPT; // It has printed why.
	}

	const Ref<AnimatedImageTexture> texture = AnimatedImageTexture::create_from_animated_image(animated_image);
	texture->set_loop_mode(AnimatedImageTexture::LoopMode(int(p_options["loop_mode"])));
	texture->set_speed_scale(p_options["speed_scale"]);
	texture->set_clock(p_options["clock"]);
	texture->set_mipmaps(p_options["mipmaps"]);
	return ResourceSaver::save(texture, p_save_path + ".res");
}
