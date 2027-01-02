/**************************************************************************/
/*  export_template_source_dialog.cpp                                     */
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

#include "export_template_source_dialog.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/truely_version.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/settings/editor_settings.h"

void ExportTemplateSourceDialog::_action_pressed(const String &p_action) {
	if (p_action == "download") {
		OS::get_singleton()->shell_open(truely_version_download_url());
	} else if (p_action == "install") {
		file_dialog->popup_file_dialog();
	}
}

void ExportTemplateSourceDialog::_install(const String &p_file) {
	hide(); // First, or a warning would lie inside of this window.
	EditorNode::get_singleton()->install_export_templates_from_file(p_file);
	installed.call_deferred();
	// Not earlier: unpacking draws frames, and a window that is freed in one of them still sends its signal.
	queue_free();
}

void ExportTemplateSourceDialog::popup_for(const String &p_template_name, const Callable &p_installed) {
	ExportTemplateSourceDialog *dialog = memnew(ExportTemplateSourceDialog);
	dialog->installed = p_installed;
	dialog->set_text(vformat(TTR("The template \"%s\" is in the .NET export templates of this engine (.tpz file).\n\n1. Open the download page and load the file that ends with \"_export-templates_dotnet.tpz\".\n2. Click Install from File and choose it."), p_template_name));
	// Over the export window, which is exclusive.
	dialog->popup_exclusive_centered(EditorNode::get_singleton()->get_gui_base());
}

ExportTemplateSourceDialog::ExportTemplateSourceDialog() {
	set_title(TTRC("Get the Template"));
	set_ok_button_text(TTRC("Close"));
	add_button(TTRC("Open Download Page"), true, "download");
	add_button(TTRC("Install from File..."), true, "install");
	connect("custom_action", callable_mp(this, &ExportTemplateSourceDialog::_action_pressed));
	connect(SceneStringName(confirmed), callable_mp((Node *)this, &Node::queue_free));
	connect(SNAME("canceled"), callable_mp((Node *)this, &Node::queue_free));

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_title(TTRC("Select Template File"));
	file_dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_current_dir(EDITOR_DEF("_export_template_download_directory", ""));
	file_dialog->add_filter("*.tpz", TTRC("Godot Export Templates"));
	file_dialog->connect("file_selected", callable_mp(this, &ExportTemplateSourceDialog::_install));
	add_child(file_dialog);
}
