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

#include "clip_writer_webm.h"
#include "movie_writer_webm.h"
#include "video_stream_webm.h"
#include "video_stream_webm_resource_format.h"

#include "core/io/resource_own_formats.h"
#include "core/object/class_db.h"

// Extends ResourceFormatLoaderWebm with the import rule, all base type hints and a header check.
static Ref<ResourceFormatLoaderVideoStreamWebm> resource_loader_webm;
#ifdef WEBM_ENCODER_ENABLED
static MovieWriterWebM *writer_webm = nullptr;
#endif

void initialize_webm_module(ModuleInitializationLevel p_level) {
#ifdef WEBM_ENCODER_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_SERVERS) {
		if constexpr (GD_IS_CLASS_ENABLED(MovieWriterWebM)) {
			writer_webm = memnew(MovieWriterWebM);
			MovieWriter::add_writer(writer_webm);
		}
	}
#endif
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		resource_loader_webm.instantiate();
		ResourceLoader::add_resource_format_loader(resource_loader_webm, true);
		GDREGISTER_CLASS(VideoStreamWebm);
		ResourceOwnFormats::add_class("VideoStreamWebm", ResourceOwnFormats::SCOPE_EDITOR_DIALOGS, false);
#ifdef WEBM_ENCODER_ENABLED
		ClipWriter::add_format(ClipWriter::FORMAT_WEBM, "webm", ClipWriterWebM::create_webm);
#endif
	}
}

void uninitialize_webm_module(ModuleInitializationLevel p_level) {
#ifdef WEBM_ENCODER_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_SERVERS) {
		if constexpr (GD_IS_CLASS_ENABLED(MovieWriterWebM)) {
			memdelete(writer_webm);
		}
	}
#endif
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		ResourceOwnFormats::remove_class("VideoStreamWebm");
		ResourceLoader::remove_resource_format_loader(resource_loader_webm);
		resource_loader_webm.unref();
	}
}
