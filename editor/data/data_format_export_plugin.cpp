/**************************************************************************/
/*  data_format_export_plugin.cpp                                         */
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

#include "data_format_export_plugin.h"

#include "core/io/file_access.h"
#include "core/io/resource_format_text_data.h"
#include "editor/data/editor_data_formats.h"
#include "editor/export/editor_export_preset.h"
#include "editor/file_system/editor_file_system.h"

bool DataFormatExportPlugin::is_data_file(const String &p_path) {
	if (ResourceFormatLoaderTextData::is_engine_file(p_path)) {
		return false; // A packed `override.cfg` changes the settings of the game.
	}
	const EditorDataFormats *formats = EditorDataFormats::get_singleton();
	return formats != nullptr && formats->get_format_for_file(p_path).is_valid();
}

void DataFormatExportPlugin::_collect(EditorFileSystemDirectory *p_dir, Vector<String> &r_paths) const {
	for (int i = 0; i < p_dir->get_subdir_count(); i++) {
		_collect(p_dir->get_subdir(i), r_paths);
	}
	const Ref<EditorExportPreset> preset = get_export_preset();
	for (int i = 0; i < p_dir->get_file_count(); i++) {
		const String path = p_dir->get_file_path(i);
		if (p_dir->get_file_type(i) != "TextFile" || !is_data_file(path)) {
			continue;
		}
		if (preset.is_valid() && preset->get_file_export_mode(path) == EditorExportPreset::MODE_FILE_REMOVE) {
			continue;
		}
		r_paths.push_back(path);
	}
}

void DataFormatExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	const Ref<EditorExportPreset> preset = get_export_preset();
	if (preset.is_valid() && preset->get_export_filter() != EditorExportPreset::EXPORT_ALL_RESOURCES) {
		return; // The selected scenes, the include filter and the dependencies decide, as for every file.
	}
	EditorFileSystem *file_system = EditorFileSystem::get_singleton();
	if (file_system == nullptr || file_system->get_filesystem() == nullptr) {
		return;
	}
	Vector<String> paths;
	_collect(file_system->get_filesystem(), paths);
	for (const String &path : paths) {
		add_file(path, FileAccess::get_file_as_bytes(path), false);
	}
}
