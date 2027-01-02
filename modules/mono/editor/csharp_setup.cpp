/**************************************************************************/
/*  csharp_setup.cpp                                                      */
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

#include "csharp_setup.h"

#include "../csharp_script.h"
#include "../godotsharp_dirs.h"
#include "../mono_gd/gd_mono.h"
#include "../utils/path_utils.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/string/char_utils.h"
#include "core/version.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_node.h"
#include "editor/export/editor_export_platform.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "servers/display/display_server.h"

#define SETTING_ASSEMBLY_NAME "dotnet/project/assembly_name"
#define SETTING_LEAVE_OUT "dotnet/project/leave_out_csharp_files"

// The two files are the same as those of `ProjectGenerator.cs` and `DotNetSolution.cs`, which only run while C# does.

// As in `build_assemblies.py`: "4.8.0", "4.8.0-beta.3".
static String _get_sdk_version() {
	const String version = vformat("%d.%d.%d", GODOT_VERSION_MAJOR, GODOT_VERSION_MINOR, GODOT_VERSION_PATCH);
	String status = GODOT_VERSION_STATUS;
	if (status == "stable") {
		return version;
	}
	int number_at = status.length();
	while (number_at > 0 && is_digit(status[number_at - 1])) {
		number_at--;
	}
	if (number_at < status.length()) {
		status = status.insert(number_at, ".");
	}
	return version + "-" + status;
}

// As `IdentifierUtils.SanitizeQualifiedIdentifier()`.
static String _get_namespace(const String &p_name) {
	PackedStringArray parts = p_name.split(".");
	for (String &part : parts) {
		String identifier;
		for (int i = 0; i < part.length(); i++) {
			const char32_t c = part[i];
			if (is_unicode_identifier_start(c) || c == '_' || (!identifier.is_empty() && is_unicode_identifier_continue(c))) {
				identifier += c;
			}
		}
		if (identifier.is_empty()) {
			identifier = "Empty";
		}
		if (part.begins_with("@") || CSharpLanguage::get_singleton()->get_reserved_words().has(identifier) || (identifier.begins_with("__") && identifier.length() > 2 && identifier[2] != '_')) {
			identifier = "@" + identifier;
		}
		part = identifier;
	}
	return String(".").join(parts);
}

static String _make_project_text(const String &p_name) {
	const String root_namespace = _get_namespace(p_name);
	String text;
	text += "<Project Sdk=\"Godot.NET.Sdk/" + _get_sdk_version() + "\">\n";
	text += "  <PropertyGroup>\n";
	text += "    <TargetFramework>net10.0</TargetFramework>\n";
	text += "    <TargetFramework Condition=\" '$(GodotTargetPlatform)' == 'android' \">net10.0</TargetFramework>\n";
	text += "    <EnableDynamicLoading>true</EnableDynamicLoading>\n";
	if (root_namespace != p_name) {
		text += "    <RootNamespace>" + root_namespace + "</RootNamespace>\n";
	}
	text += "  </PropertyGroup>\n"
			"</Project>";
#ifdef WINDOWS_ENABLED
	text = text.replace("\n", "\r\n");
#endif
	return text;
}

static String _make_solution_text(const String &p_name, const String &p_project_path) {
	uint8_t bytes[16];
	OS::get_singleton()->get_entropy(bytes, sizeof(bytes));
	bytes[6] = (bytes[6] & 0x0F) | 0x40; // Version 4, random.
	bytes[8] = (bytes[8] & 0x3F) | 0x80;
	String guid = String::hex_encode_buffer(bytes, sizeof(bytes)).to_upper();
	for (int at : { 20, 16, 12, 8 }) {
		guid = guid.insert(at, "-");
	}

	String solution_configs;
	String project_configs;
	for (const String config : { "Debug", "ExportDebug", "ExportRelease" }) {
		const String platform = config + "|Any CPU";
		solution_configs += "\t" + platform + " = " + platform + "\n";
		project_configs += "\t\t{" + guid + "}." + platform + ".ActiveCfg = " + platform + "\n";
		project_configs += "\t\t{" + guid + "}." + platform + ".Build.0 = " + platform + "\n";
	}
	String text = String::chr(0xFEFF); // Visual Studio wants the byte order mark.
	text += "Microsoft Visual Studio Solution File, Format Version 12.00\n";
	text += "# Visual Studio 2012\n";
	text += "Project(\"{FAE04EC0-301F-11D3-BF4B-00C04F79EFBC}\") = \"" + p_name + "\", \"" + p_project_path.replace_char('/', '\\') + "\", \"{" + guid + "}\"\n";
	text += "EndProject\n";
	text += "Global\n";
	text += "\tGlobalSection(SolutionConfigurationPlatforms) = preSolution\n";
	text += solution_configs;
	text += "\tEndGlobalSection\n";
	text += "\tGlobalSection(ProjectConfigurationPlatforms) = postSolution\n";
	text += project_configs;
	text += "\tEndGlobalSection\n";
	text += "EndGlobal\n";
	return text;
}

static String _get_project_path(const String &p_name) {
	return ProjectSettings::get_singleton()->globalize_path("res://" + p_name + ".csproj").simplify_path();
}

// The projects a solution names, as absolute paths. A folder of the solution counts, too.
static PackedStringArray _get_solution_projects(const String &p_solution_path) {
	const bool is_xml = p_solution_path.has_extension("slnx");
	const PackedStringArray entries = FileAccess::get_file_as_string(p_solution_path).split(is_xml ? "<Project " : "\nProject(\"");
	PackedStringArray projects;
	for (int i = 1; i < entries.size(); i++) {
		String path = is_xml ? entries[i].get_slice("Path=\"", 1).get_slice("\"", 0) : entries[i].get_slice("\"", 4);
		path = path.replace_char('\\', '/');
		if (!path.is_absolute_path()) {
			path = p_solution_path.get_base_dir().path_join(path);
		}
		projects.push_back(path.simplify_path());
	}
	return projects;
}

// The solution file of this project, or where a new one belongs.
static String _get_solution_path(const String &p_name) {
	const String setting = GLOBAL_GET("dotnet/project/solution_directory");
	const String dir = ProjectSettings::get_singleton()->globalize_path(setting.begins_with("res://") ? setting : "res://" + setting).simplify_path();
	for (const String &file : DirAccess::get_files_at(dir)) {
		if ((file.has_extension("sln") || file.has_extension("slnx")) && _get_solution_projects(dir.path_join(file)).has(_get_project_path(p_name))) {
			return dir.path_join(file);
		}
	}
	return dir.path_join(p_name + ".sln");
}

static bool _write_text(const String &p_path, const String &p_text) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	return file.is_valid() && file->store_string(p_text);
}

// Makes the missing files only. All or nothing: false leaves the project as it was.
static bool _add_csharp() {
	const String name = Path::get_csharp_project_name();
	const String project_path = _get_project_path(name);
	const String solution_path = _get_solution_path(name);

	const bool has_project = FileAccess::exists(project_path); // It can have come while the question was open.
	const bool has_solution = FileAccess::exists(solution_path);
	bool added = has_solution || _write_text(solution_path, _make_solution_text(name, Path::relative_to(project_path, solution_path.get_base_dir())));
	// Last, because this file says that the project uses C#.
	added = added && (has_project || _write_text(project_path, _make_project_text(name)));
	if (added) {
		// The game can get another name later, its C# keeps this one.
		const Variant old_name = ProjectSettings::get_singleton()->get_setting(SETTING_ASSEMBLY_NAME);
		const Variant old_leave_out = ProjectSettings::get_singleton()->get_setting(SETTING_LEAVE_OUT);
		ProjectSettings::get_singleton()->set_setting(SETTING_ASSEMBLY_NAME, name);
		ProjectSettings::get_singleton()->set_setting(SETTING_LEAVE_OUT, false);
		added = ProjectSettings::get_singleton()->save() == OK;
		if (!added) {
			// Or the next save writes them after all.
			ProjectSettings::get_singleton()->set_setting(SETTING_ASSEMBLY_NAME, old_name);
			ProjectSettings::get_singleton()->set_setting(SETTING_LEAVE_OUT, old_leave_out);
		}
	}
	if (!added && !has_project && FileAccess::exists(project_path)) {
		DirAccess::remove_absolute(project_path);
	}
	if (!added && !has_solution && FileAccess::exists(solution_path)) {
		DirAccess::remove_absolute(solution_path);
	}
	return added;
}

// What Remove C# takes away. A solution that holds more than this project stays.
static PackedStringArray _get_removable_files() {
	const String name = Path::get_csharp_project_name();
	const String project_path = _get_project_path(name);
	PackedStringArray files = { project_path };
	const String solution_path = _get_solution_path(name);
	if (FileAccess::exists(solution_path)) {
		const PackedStringArray projects = _get_solution_projects(solution_path);
		if (projects.size() == 1 && projects[0] == project_path) {
			files.push_back(solution_path);
		}
	}
	return files;
}

static String _get_other_project_file() {
	String file;
	CSharpLanguage::get_project_state(&file);
	return file;
}

void CSharpSetup::_find_scripts(EditorFileSystemDirectory *p_dir, PackedStringArray &r_addons, bool &r_outside_of_addons) {
	for (int i = 0; i < p_dir->get_subdir_count(); i++) {
		_find_scripts(p_dir->get_subdir(i), r_addons, r_outside_of_addons);
	}
	for (int i = 0; i < p_dir->get_file_count(); i++) {
		if (!p_dir->get_file(i).has_extension("cs")) {
			continue; // Before the path is built: this runs after every change of the files.
		}
		const String path = p_dir->get_file_path(i);
		if (!CSharpLanguage::is_project_script(path)) {
			continue;
		}
		const PackedStringArray parts = path.trim_prefix("res://").split("/");
		if (parts[0] != "addons" || parts.size() < 3) {
			r_outside_of_addons = true;
		} else if (!r_addons.has(parts[1])) {
			r_addons.push_back(parts[1]);
		}
	}
}

bool CSharpSetup::_has_scripts() {
	PackedStringArray addons;
	bool outside_of_addons = false;
	_find_scripts(EditorFileSystem::get_singleton()->get_filesystem(), addons, outside_of_addons);
	return outside_of_addons || !addons.is_empty();
}

void CSharpSetup::_removed_in_editor() {
	removed_in_editor = true;
}

void CSharpSetup::_filesystem_changed() {
	if (EditorFileSystem::get_singleton()->is_scanning() || EditorNode::get_singleton()->is_exiting()) {
		return;
	}
	if (EditorExportPlatform::is_csharp_project()) {
		// Files that went away outside of the editor, for example by git, are no reason to ask.
		const bool has_scripts = _has_scripts();
		if (had_scripts && !has_scripts && removed_in_editor && !EditorNode::is_cmdline_mode()) {
			callable_mp(this, &CSharpSetup::_ask).call_deferred(QUESTION_REMOVE);
		}
		had_scripts = has_scripts;
	}
	removed_in_editor = false;
	_check_state();
}

// Also after each scan: for the editor, a `.csproj` that comes alone is no change of the files.
void CSharpSetup::_check_state() {
	if (EditorFileSystem::get_singleton()->is_scanning() || EditorNode::get_singleton()->is_exiting() || CSharpLanguage::get_singleton()->get_godotsharp_editor() != nullptr) {
		return;
	}

	Question question = QUESTION_ADD_FOR_FILES;
	switch (CSharpLanguage::get_project_state()) {
		case CSharpLanguage::ProjectState::NO_PROJECT_FILE: {
			if (GLOBAL_GET(SETTING_LEAVE_OUT) || asked & (1 << QUESTION_ADD_FOR_FILES) || !_has_scripts()) {
				return;
			}
		} break;
		case CSharpLanguage::ProjectState::OTHER_PROJECT_FILE: {
			question = QUESTION_USE_OTHER_FILE;
		} break;
		case CSharpLanguage::ProjectState::NOT_STARTED: {
			question = QUESTION_RESTART;
		} break;
		case CSharpLanguage::ProjectState::ENGINE_FILES_MISSING: {
			question = QUESTION_ENGINE_FILES_MISSING;
		} break;
		case CSharpLanguage::ProjectState::DOTNET_MISSING: {
			question = QUESTION_DOTNET_MISSING;
		} break;
		case CSharpLanguage::ProjectState::RUNNING:
			return;
	}
	if (!(asked & (1 << question))) {
		// Not now: the editor is in the middle of its own work.
		asked |= 1 << question;
		callable_mp(this, &CSharpSetup::_ask).call_deferred(question);
	}
}

void CSharpSetup::_ask(int p_question) {
	if (EditorNode::is_cmdline_mode()) {
		return; // Nothing is printed: an export and `--build-solutions` have their own errors.
	}
	const String add_text = TTR("The editor makes the C# project file, saves your open scenes and restarts once.");
	String title;
	String text;
	String yes;
	String no = TTR("Not now");
	switch (p_question) {
		case QUESTION_ADD: {
			title = TTR("Add C#");
			text = TTR("This project has no C# yet.") + "\n\n" + add_text;
			yes = TTR("Add C#");
			asked |= 1 << QUESTION_ADD_FOR_FILES; // The same question.
		} break;
		case QUESTION_ADD_FOR_FILES: {
			PackedStringArray addons;
			bool outside_of_addons = false;
			_find_scripts(EditorFileSystem::get_singleton()->get_filesystem(), addons, outside_of_addons);
			title = TTR("Add C#");
			if (outside_of_addons || addons.is_empty()) {
				text = TTR("This project has C# files, but C# is not set up yet.");
			} else if (addons.size() == 1) {
				text = vformat(TTR("The addon %s contains C# files, but C# is not set up in this project yet."), addons[0]);
			} else {
				text = vformat(TTR("The addons %s contain C# files, but C# is not set up in this project yet."), String(", ").join(addons));
			}
			text += "\n\n" + add_text;
			yes = TTR("Add C#");
		} break;
		case QUESTION_ADD_WITHOUT_DOTNET: {
			title = TTR("Add C#");
			text = TTR(".NET SDK 10.0 or later is needed and was not found on this computer.");
			yes = TTR("Get .NET");
		} break;
		case QUESTION_RESTART: {
			title = TTR("This Project Uses C# Now");
			text = TTR("The editor saves your open scenes and restarts once.");
			yes = TTR("Restart");
		} break;
		case QUESTION_DOTNET_MISSING: {
			title = TTR(".NET Is Missing");
			text = EditorExportPlatform::get_csharp_error() + "\n\n" + TTR("You can edit scenes and GDScript. C# scripts do not run, and the project cannot be exported.");
			yes = TTR("Get .NET");
			no = TTR("Go on without C#");
		} break;
		case QUESTION_USE_OTHER_FILE: {
			title = TTR("C# Project File Not Found");
			text = EditorExportPlatform::get_csharp_error();
			yes = vformat(TTR("Use %s"), _get_other_project_file());
		} break;
		case QUESTION_ENGINE_FILES_MISSING: {
			title = TTR("C# Files Of The Engine Are Missing");
			text = TTR("This project uses C#, but the folder GodotSharp was not found beside the editor. Unpack the whole download again.");
			yes = TTR("OK");
			no = String();
		} break;
		case QUESTION_REMOVE: {
			const PackedStringArray files = _get_removable_files();
			title = TTR("Remove C#");
			text = TTR("No C# files are left. Remove C# from this project?") + "\n\n";
			if (files.size() == 1) {
				text += vformat(TTR("%s goes into the trash."), files[0].get_file());
			} else {
				text += vformat(TTR("%s and %s go into the trash."), files[0].get_file(), files[1].get_file());
			}
			yes = TTR("Remove");
		} break;
	}

	AcceptDialog *dialog = memnew(AcceptDialog);
	dialog->set_title(title);
	dialog->set_text(text);
	dialog->set_autowrap(true);
	dialog->get_label()->set_custom_minimum_size(Size2(420, 0) * EDSCALE);
	dialog->set_ok_button_text(yes);
	if (p_question == QUESTION_ADD_FOR_FILES || p_question == QUESTION_USE_OTHER_FILE) {
		dialog->add_button(TTR("Leave them out"), DisplayServer::get_singleton()->get_swap_cancel_ok(), "leave_out");
		dialog->connect("custom_action", callable_mp(this, &CSharpSetup::_leave_out));
		dialog->connect("custom_action", callable_mp((Node *)dialog, &Node::queue_free).unbind(1));
	}
	Button *no_button = no.is_empty() ? nullptr : dialog->add_cancel_button(no);
	dialog->connect(SceneStringName(confirmed), callable_mp(this, &CSharpSetup::_accepted).bind(p_question));
	dialog->connect(SceneStringName(confirmed), callable_mp((Node *)dialog, &Node::queue_free));
	dialog->connect("canceled", callable_mp(this, &CSharpSetup::_canceled));
	dialog->connect("canceled", callable_mp((Node *)dialog, &Node::queue_free));
	dialog->popup_exclusive_centered(EditorNode::get_singleton());
	if (p_question == QUESTION_REMOVE) {
		no_button->grab_focus(); // Enter never throws something away.
	}
}

void CSharpSetup::_accepted(int p_question) {
	// The script belongs to this answer only: canceling the name of a new scene must not leave it waiting.
	const Callable create = create_script;
	create_script = Callable();
	switch (p_question) {
		case QUESTION_ADD:
		case QUESTION_ADD_FOR_FILES: {
			// First look, then ask for names and make files. Otherwise the project could not be exported any more.
			if (!DirAccess::exists(GodotSharpDirs::get_api_assemblies_dir())) {
				_ask(QUESTION_ENGINE_FILES_MISSING);
				return;
			}
			if (!GDMono::is_dotnet_sdk_found()) {
				_ask(QUESTION_ADD_WITHOUT_DOTNET);
				return;
			}
		} break;
		case QUESTION_ADD_WITHOUT_DOTNET:
		case QUESTION_DOTNET_MISSING: {
			OS::get_singleton()->shell_open("https://get.dot.net");
			return;
		}
		case QUESTION_ENGINE_FILES_MISSING:
			return;
		case QUESTION_REMOVE: {
			// C# goes on until the next start of the editor.
			for (const String &file : _get_removable_files()) {
				if (OS::get_singleton()->move_to_trash(file) != OK) {
					EditorNode::get_singleton()->show_warning(vformat(TTR("%s could not be moved into the trash."), file.get_file()));
					break;
				}
			}
			// Its tag C# goes, too. The save keeps it when a `.csproj` of another name lies there.
			PackedStringArray features = GLOBAL_GET("application/config/features");
			features.erase("C#");
			ProjectSettings::get_singleton()->set_setting("application/config/features", features);
			ProjectSettings::get_singleton()->save();
			EditorFileSystem::get_singleton()->scan_changes();
			return;
		}
		default:
			break;
	}
	// Saving can ask for the name of a new scene. Canceled there: nothing was made, and nothing restarts.
	EditorNode::get_singleton()->save_all(callable_mp(this, &CSharpSetup::_change_project).bind(p_question, EditorNode::get_editor_data().get_edited_scene(), create));
}

void CSharpSetup::_canceled() {
	create_script = Callable();
}

void CSharpSetup::_leave_out(const String &p_action) {
	create_script = Callable();
	ProjectSettings::get_singleton()->set_setting(SETTING_LEAVE_OUT, true);
	if (ProjectSettings::get_singleton()->save() != OK) {
		EditorNode::get_singleton()->show_warning(TTR("The project settings could not be saved."));
	}
}

void CSharpSetup::_change_project(int p_question, int p_scene, const Callable &p_create_script) {
	if (EditorNode::get_singleton()->is_anything_unsaved()) {
		EditorNode::get_singleton()->show_warning(TTR("Not everything could be saved, so nothing was changed."));
		return;
	}

	bool changed = true;
	if (p_question == QUESTION_ADD || p_question == QUESTION_ADD_FOR_FILES) {
		changed = _add_csharp();
	} else if (p_question == QUESTION_USE_OTHER_FILE) {
		const Variant old_name = ProjectSettings::get_singleton()->get_setting(SETTING_ASSEMBLY_NAME);
		ProjectSettings::get_singleton()->set_setting(SETTING_ASSEMBLY_NAME, _get_other_project_file().get_basename());
		changed = ProjectSettings::get_singleton()->save() == OK;
		if (!changed) {
			ProjectSettings::get_singleton()->set_setting(SETTING_ASSEMBLY_NAME, old_name);
		}
	}
	if (!changed) {
		EditorNode::get_singleton()->show_warning(TTR("The files of the project could not be written, so nothing was changed."));
		return;
	}

	if (p_create_script.is_valid()) {
		// Asking for names may have switched to another scene. The script belongs to the selection in this one.
		EditorNode::get_singleton()->set_current_scene(p_scene);
		p_create_script.call();
		EditorNode::get_singleton()->save_all(callable_mp(this, &CSharpSetup::_restart));
	} else {
		_restart();
	}
}

void CSharpSetup::_restart() {
	EditorNode::get_singleton()->restart_editor();
}

bool CSharpSetup::ask_before_script(const Callable &p_create_script) {
	if (singleton == nullptr || EditorNode::is_cmdline_mode() || CSharpLanguage::get_singleton()->get_godotsharp_editor() != nullptr) {
		return false;
	}
	Question question = QUESTION_ADD;
	switch (CSharpLanguage::get_project_state()) {
		case CSharpLanguage::ProjectState::NO_PROJECT_FILE:
			break;
		case CSharpLanguage::ProjectState::OTHER_PROJECT_FILE: {
			question = QUESTION_USE_OTHER_FILE;
		} break;
		case CSharpLanguage::ProjectState::NOT_STARTED: {
			question = QUESTION_RESTART;
		} break;
		default:
			return false; // C# is set up, only this computer cannot run it. The script is made as text.
	}
	singleton->create_script = p_create_script;
	callable_mp(singleton, &CSharpSetup::_ask).call_deferred(question);
	return true;
}

void CSharpSetup::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY && !Engine::get_singleton()->is_recovery_mode_hint()) {
		EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &CSharpSetup::_filesystem_changed));
		EditorFileSystem::get_singleton()->connect("sources_changed", callable_mp(this, &CSharpSetup::_check_state).unbind(1));
		FileSystemDock::get_singleton()->connect("file_removed", callable_mp(this, &CSharpSetup::_removed_in_editor).unbind(1));
		FileSystemDock::get_singleton()->connect("folder_removed", callable_mp(this, &CSharpSetup::_removed_in_editor).unbind(1));
		FileSystemDock::get_singleton()->connect("files_moved", callable_mp(this, &CSharpSetup::_removed_in_editor).unbind(2));
	}
}

CSharpSetup::CSharpSetup() {
	singleton = this;
}

CSharpSetup::~CSharpSetup() {
	singleton = nullptr;
}
