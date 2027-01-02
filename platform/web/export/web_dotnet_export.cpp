/**************************************************************************/
/*  web_dotnet_export.cpp                                                 */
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

#include "web_dotnet_export.h"

#include "core/io/dir_access.h"
#include "core/io/zip_io.h"
#include "core/os/time.h"
#include "editor/export/editor_export.h"
#include "editor/export/editor_export_plugin.h"

Object *WebDotNetExport::_get_plugin() {
	for (const Ref<EditorExportPlugin> &plugin : EditorExport::get_singleton()->get_export_plugins()) {
		if (plugin->has_method("BuildWebProgram")) {
			return plugin.ptr();
		}
	}
	return nullptr;
}

String WebDotNetExport::find_problem() {
	Object *plugin = _get_plugin();
	if (!plugin) {
		return TTR("This project uses C#, but C# does not run in this editor. Use the .NET edition of this engine, and install the .NET it asks for.");
	}
	return plugin->call("FindWebProblem");
}

bool WebDotNetExport::can_install_tools() {
	Object *plugin = _get_plugin();
	return plugin && bool(plugin->call("CanInstallWebTools"));
}

void WebDotNetExport::install_tools(const Callable &p_finished) {
	Object *plugin = _get_plugin();
	ERR_FAIL_NULL(plugin);
	plugin->call("InstallWebTools", p_finished);
}

String WebDotNetExport::build_program(EditorExportPlatform *p_platform, const String &p_template_path, bool p_debug, bool p_quick, int p_step_count) {
	Object *plugin = _get_plugin();
	ERR_FAIL_NULL_V(plugin, String());
	return plugin->call("BuildWebProgram", Ref<EditorExportPlatform>(p_platform), p_template_path, p_debug, p_quick, p_step_count);
}

Error WebDotNetExport::make_empty_dir(const String &p_dir) {
	remove_dir(p_dir);
	return DirAccess::make_dir_recursive_absolute(p_dir);
}

void WebDotNetExport::remove_dir(const String &p_dir) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_valid()) {
		dir->erase_contents_recursive();
		dir.unref();
		DirAccess::remove_absolute(p_dir);
	}
}

uint64_t WebDotNetExport::get_dir_size(const String &p_dir) {
	uint64_t size = 0;
	for (const String &file : DirAccess::get_files_at(p_dir)) {
		size += FileAccess::get_size(p_dir.path_join(file));
	}
	return size;
}

Error WebDotNetExport::copy_page(const String &p_from, const String &p_to) {
	Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	for (const String &file : DirAccess::get_files_at(p_from)) {
		const Error err = dir->copy(p_from.path_join(file), p_to.path_join(file));
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

Error WebDotNetExport::pack_page(const String &p_from, const String &p_page, const String &p_zip_path) {
	// Beside the page first, so a full disk leaves no broken ZIP file in the target folder.
	const String packed = p_from + ".zip";
	Ref<FileAccess> io_file;
	zlib_filefunc_def io = zipio_create_io(&io_file);
	zipFile zip = zipOpen2(packed.utf8().get_data(), APPEND_STATUS_CREATE, nullptr, &io);
	ERR_FAIL_NULL_V(zip, ERR_FILE_CANT_WRITE);

	const Dictionary now = Time::get_singleton()->get_datetime_dict_from_system();
	zip_fileinfo info = {};
	info.tmz_date.tm_year = now["year"];
	info.tmz_date.tm_mon = int(now["month"]) - 1; // Here the months start at 0.
	info.tmz_date.tm_mday = now["day"];
	info.tmz_date.tm_hour = now["hour"];
	info.tmz_date.tm_min = now["minute"];
	info.tmz_date.tm_sec = now["second"];

	bool complete = true;
	PackedStringArray files = DirAccess::get_files_at(p_from);
	// A site for games looks for an `index.html`, whatever the page is called.
	if (!files.has("index.html")) {
		files.push_back("index.html");
	}
	for (const String &file : files) {
		const String source = p_from.path_join(file);
		const Vector<uint8_t> data = FileAccess::get_file_as_bytes(FileAccess::exists(source) ? source : p_from.path_join(p_page));
		// 1 << 11: the name is UTF-8.
		complete = complete && zipOpenNewFileInZip4(zip, file.utf8().get_data(), &info, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED, Z_DEFAULT_COMPRESSION, 0, -MAX_WBITS, DEF_MEM_LEVEL, Z_DEFAULT_STRATEGY, nullptr, 0, 0, 1 << 11) == ZIP_OK;
		complete = complete && zipWriteInFileInZip(zip, data.ptr(), data.size()) == ZIP_OK;
		complete = complete && zipCloseFileInZip(zip) == ZIP_OK;
	}
	complete = zipClose(zip, nullptr) == ZIP_OK && complete;

	Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	const Error err = complete ? dir->copy(packed, p_zip_path) : ERR_FILE_CANT_WRITE;
	dir->remove(packed);
	return err;
}
