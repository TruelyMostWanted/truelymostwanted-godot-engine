/**************************************************************************/
/*  editor_run.cpp                                                        */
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

#include "editor_run.h"

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "editor/debugger/editor_debugger_node.h"
#include "editor/editor_node.h"
#include "editor/run/run_instances_dialog.h"
#include "editor/settings/editor_settings.h"
#include "main/main.h"
#include "servers/display/display_server.h"

// The project, and the connection to this editor.
static void _add_project_arguments(List<String> &r_args, const String &p_debug_uri) {
	for (const String &a : Main::get_forwardable_cli_arguments(Main::CLI_SCOPE_PROJECT)) {
		r_args.push_back(a);
	}

	String resource_path = ProjectSettings::get_singleton()->get_resource_path();
	if (!resource_path.is_empty()) {
		r_args.push_back("--path");
		r_args.push_back(resource_path.replace(" ", "%20"));
	}

	if (!p_debug_uri.is_empty()) {
		r_args.push_back("--remote-debug");
		r_args.push_back(p_debug_uri);
	}

	r_args.push_back("--editor-pid");
	r_args.push_back(itos(OS::get_singleton()->get_process_id()));
}

static void _add_breakpoint_arguments(List<String> &r_args) {
	List<String> breakpoints;
	EditorNode::get_editor_data().get_editor_breakpoints(&breakpoints);

	if (!breakpoints.is_empty()) {
		r_args.push_back("--breakpoints");
		String bpoints;
		for (const List<String>::Element *E = breakpoints.front(); E; E = E->next()) {
			bpoints += E->get().replace(" ", "%20");
			if (E->next()) {
				bpoints += ",";
			}
		}

		r_args.push_back(bpoints);
	}

	if (EditorDebuggerNode::get_singleton()->is_skip_breakpoints()) {
		r_args.push_back("--skip-breakpoints");
	}
}

// Checks the `user://` folder in the arguments of one game, as the game itself will do at its start.
static bool _check_user_dir(const List<String> &p_args, const String &p_project_dir, String &r_error) {
	String user_dir;
	if (!OS::find_user_dir(p_args.front(), user_dir)) {
		return true;
	}

	String base_dir = p_project_dir;
#if defined(WEB_ENABLED) || defined(ANDROID_ENABLED) || defined(APPLE_EMBEDDED_ENABLED)
	base_dir = OS::get_singleton()->get_user_data_dir(String()); // The storage of the app.
#endif
	String full_path;
	return OS::check_user_dir(user_dir, base_dir, full_path, r_error) == OK;
}

EditorRun::Status EditorRun::get_status() const {
	return status;
}

String EditorRun::get_running_scene() const {
	return running_scene;
}

List<String> EditorRun::get_editor_arguments(const String &p_debug_uri, const String &p_scene, const String &p_write_movie, const Vector<String> &p_run_args) {
	List<String> args;
	_add_project_arguments(args, p_debug_uri);

	bool debug_collisions = EditorSettings::get_singleton()->get_project_metadata("debug_options", "run_debug_collisions", false);
	bool debug_paths = EditorSettings::get_singleton()->get_project_metadata("debug_options", "run_debug_paths", false);
	bool debug_navigation = EditorSettings::get_singleton()->get_project_metadata("debug_options", "run_debug_navigation", false);
	bool debug_avoidance = EditorSettings::get_singleton()->get_project_metadata("debug_options", "run_debug_avoidance", false);
	bool debug_canvas_redraw = EditorSettings::get_singleton()->get_project_metadata("debug_options", "run_debug_canvas_redraw", false);
	bool debug_mute_audio = EditorDebuggerNode::get_singleton()->get_debug_mute_audio();

	if (debug_collisions) {
		args.push_back("--debug-collisions");
	}

	if (debug_paths) {
		args.push_back("--debug-paths");
	}

	if (debug_navigation) {
		args.push_back("--debug-navigation");
	}

	if (debug_avoidance) {
		args.push_back("--debug-avoidance");
	}

	if (debug_canvas_redraw) {
		args.push_back("--debug-canvas-item-redraw");
	}

	if (debug_mute_audio) {
		args.push_back("--debug-mute-audio");
	}

	if (p_write_movie != "") {
		args.push_back("--write-movie");
		args.push_back(p_write_movie);
		args.push_back("--fixed-fps");
		args.push_back(itos(GLOBAL_GET("editor/movie_writer/fps")));
		if (bool(GLOBAL_GET("editor/movie_writer/disable_vsync"))) {
			args.push_back("--disable-vsync");
		}
	}

#ifndef ANDROID_ENABLED
	WindowPlacement window_placement = get_window_placement();
	if (window_placement.position != Point2i(INT_MAX, INT_MAX)) {
		args.push_back("--position");
		args.push_back(itos(window_placement.position.x) + "," + itos(window_placement.position.y));
	}

	if (window_placement.force_maximized) {
		args.push_back("--maximized");
	} else if (window_placement.force_fullscreen) {
		args.push_back("--fullscreen");
	}
#endif

	_add_breakpoint_arguments(args);

	if (EditorDebuggerNode::get_singleton()->is_ignore_error_breaks()) {
		args.push_back("--ignore-error-breaks");
	}

	if (!p_scene.is_empty()) {
		args.push_back("--scene");
		args.push_back(p_scene);
	}

	if (!p_run_args.is_empty()) {
		for (const String &run_arg : p_run_args) {
			args.push_back(run_arg);
		}
	}

	return args;
}

Error EditorRun::run(const String &p_scene, const String &p_write_movie, const Vector<String> &p_run_args) {
	const List<String> args = get_editor_arguments(EditorDebuggerNode::get_singleton()->get_server_uri(), p_scene, p_write_movie, p_run_args);

	String exec = OS::get_singleton()->get_executable_path();
	int instance_count = RunInstancesDialog::get_singleton()->get_instance_count();
	const String resource_path = ProjectSettings::get_singleton()->get_resource_path();

	// Check every game before the first one starts.
	for (int i = 0; i < instance_count; i++) {
		List<String> instance_args(args);
		RunInstancesDialog::get_singleton()->get_argument_list_for_instance(i, instance_args);
		String user_dir_error;
		if (!_check_user_dir(instance_args, resource_path, user_dir_error)) {
			EditorNode::get_singleton()->show_warning(TTR("Can't start the game.") + "\n" + user_dir_error);
			return ERR_FILE_BAD_PATH;
		}
	}

	for (int i = 0; i < instance_count; i++) {
		List<String> instance_args(args);
		Vector<String> program;
		RunInstancesDialog::get_singleton()->get_argument_list_for_instance(i, instance_args, &program);
		RunInstancesDialog::get_singleton()->apply_custom_features(i);
		if (instance_starting_callback) {
			instance_starting_callback(i, instance_args);
		}

#ifdef ANDROID_ENABLED
		// Each run instance is mapped to a specific process on Android, so for multiple instances run, we need to
		// specify which process to use by specifying the run instance number.
		instance_args.push_back("--run_instance");
		instance_args.push_back(itos(i));
#endif

		if (OS::get_singleton()->is_stdout_verbose()) {
			PackedStringArray output;
			output.reserve_exact(program.size() + instance_args.size() + 2);
			output.append("Running:");
			output.append_array(program);
			output.append(exec);
			for (const String &E : instance_args) {
				output.append(E);
			}
			print_line(String(" ").join(output));
		}

		ProcessID pid = 0;
		Error err = OK;
		if (program.is_empty()) {
			err = OS::get_singleton()->create_instance(instance_args, &pid);
		} else {
			// The program in front starts the engine itself, such as `prime-run %command%`.
			List<String> program_args;
			for (int j = 1; j < program.size(); j++) {
				program_args.push_back(program[j]);
			}
			program_args.push_back(exec);
			for (const String &E : instance_args) {
				program_args.push_back(E);
			}
			err = OS::get_singleton()->create_process_exact(program[0], program_args, &pid);
		}
		ERR_FAIL_COND_V(err, err);
		if (pid != 0) {
			pids.push_back(pid);
		}
	}

	status = STATUS_PLAY;
	if (!p_scene.is_empty()) {
		running_scene = p_scene;
	}
	// Clear debug features in environment
	OS::get_singleton()->unset_environment("GODOT_EDITOR_CUSTOM_FEATURES");
	return OK;
}

Error EditorRun::run_tests(const Vector<String> &p_filters, const Vector<String> &p_places) {
	for (const String &filter : p_filters) {
		// The process would refuse it and end before it connects, and the editor would wait for it.
		const String text = filter.strip_edges();
		ERR_FAIL_COND_V_MSG(text.is_empty() || text.begins_with("--") || text == "++", ERR_INVALID_PARAMETER, vformat("Invalid test filter: \"%s\".", filter));
	}

	List<String> args;
	_add_project_arguments(args, EditorDebuggerNode::get_singleton()->get_server_uri());
	_add_breakpoint_arguments(args);

	args.push_back("--headless");
	args.push_back("--user-dir");
	args.push_back(".godot/test_user"); // The real `user://` folder stays as it is.
	String user_dir_error;
	if (!_check_user_dir(args, ProjectSettings::get_singleton()->get_resource_path(), user_dir_error)) {
		EditorNode::get_singleton()->show_warning(TTR("Can't run the tests.") + "\n" + user_dir_error);
		return ERR_FILE_BAD_PATH;
	}
	args.push_back("--run-tests");
	for (const String &filter : p_filters) {
		args.push_back("--test-filter");
		args.push_back(filter);
	}
	if (!p_places.is_empty()) {
		// In a file, because a command line has a maximum length.
		const String list_path = ProjectSettings::get_singleton()->get_project_data_path().path_join("test_list.txt");
		Error file_error;
		Ref<FileAccess> file = FileAccess::open(list_path, FileAccess::WRITE, &file_error);
		ERR_FAIL_COND_V_MSG(file.is_null(), file_error, vformat("Cannot write the list of tests \"%s\".", list_path));
		file->store_string(String("\n").join(p_places));
		file->close();
		args.push_back("--test-list");
		args.push_back(list_path);
	}

	ProcessID pid = 0;
	const Error err = OS::get_singleton()->create_instance(args, &pid);
	ERR_FAIL_COND_V(err != OK, err);
	if (pid != 0) {
		pids.push_back(pid);
	}
	status = STATUS_PLAY;
	return OK;
}

bool EditorRun::request_screenshot(const Callable &p_callback) {
	if (instance_rq_screenshot_callback) {
		return instance_rq_screenshot_callback(p_callback);
	} else {
		return false;
	}
}

bool EditorRun::has_child_process(ProcessID p_pid) const {
	for (const ProcessID &E : pids) {
		if (E == p_pid) {
			return true;
		}
	}
	return false;
}

void EditorRun::stop_child_process(ProcessID p_pid) {
	if (has_child_process(p_pid)) {
		OS::get_singleton()->kill(p_pid);
		pids.erase(p_pid);
	}
}

void EditorRun::stop() {
	if (status != STATUS_STOP && pids.size() > 0) {
		for (const ProcessID &E : pids) {
			OS::get_singleton()->kill(E);
		}
		pids.clear();
	}

	status = STATUS_STOP;
	running_scene = "";
}

ProcessID EditorRun::get_current_process() const {
	if (pids.front() == nullptr) {
		return 0;
	}
	return pids.front()->get();
}

EditorRun::WindowPlacement EditorRun::get_window_placement() {
	WindowPlacement placement = WindowPlacement();
	placement.screen = EDITOR_GET("run/window_placement/screen");
	if (placement.screen == -5) {
		// Same as editor
		placement.screen = DisplayServer::get_singleton()->window_get_current_screen();
	} else if (placement.screen == -4) {
		// Previous monitor (wrap to the other end if needed)
		placement.screen = Math::wrapi(
				DisplayServer::get_singleton()->window_get_current_screen() - 1,
				0,
				DisplayServer::get_singleton()->get_screen_count());
	} else if (placement.screen == -3) {
		// Next monitor (wrap to the other end if needed)
		placement.screen = Math::wrapi(
				DisplayServer::get_singleton()->window_get_current_screen() + 1,
				0,
				DisplayServer::get_singleton()->get_screen_count());
	} else if (placement.screen == -2) {
		// Primary screen
		placement.screen = DisplayServer::get_singleton()->get_primary_screen();
	}

	Ref<ConfigFile> cfg_override;
	cfg_override.instantiate();
	if (!bool(GLOBAL_GET("application/config/disable_project_settings_override")) && FileAccess::exists("res://override.cfg")) {
		Error err = cfg_override->load("res://override.cfg");
		if (err != OK) {
			WARN_PRINT("Found override.cfg but could not load it.");
		}
	}

#define GET_CONFIG_WITH_OVERRIDE(m_section, m_key) \
	cfg_override->get_value(m_section, m_key, GLOBAL_GET(vformat("%s/%s", m_section, m_key)))

	placement.size.x = GET_CONFIG_WITH_OVERRIDE("display", "window/size/viewport_width");
	placement.size.y = GET_CONFIG_WITH_OVERRIDE("display", "window/size/viewport_height");

	Size2 desired_size;
	desired_size.x = GET_CONFIG_WITH_OVERRIDE("display", "window/size/window_width_override");
	desired_size.y = GET_CONFIG_WITH_OVERRIDE("display", "window/size/window_height_override");
	if (desired_size.x > 0 && desired_size.y > 0) {
		placement.size = desired_size;
	}

	Rect2 screen_rect = DisplayServer::get_singleton()->screen_get_usable_rect(placement.screen);

	int window_placement = EDITOR_GET("run/window_placement/rect");
	if (screen_rect != Rect2()) {
		if (DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_HIDPI)) {
			bool hidpi_proj = GET_CONFIG_WITH_OVERRIDE("display", "window/dpi/allow_hidpi");
			int display_scale = 1;

			if (OS::get_singleton()->is_hidpi_allowed()) {
				if (hidpi_proj) {
					display_scale = 1; // Both editor and project runs in hiDPI mode, do not scale.
				} else {
					display_scale = DisplayServer::get_singleton()->screen_get_max_scale(); // Editor is in hiDPI mode, project is not, scale down.
				}
			} else {
				if (hidpi_proj) {
					display_scale = (1.f / DisplayServer::get_singleton()->screen_get_max_scale()); // Editor is not in hiDPI mode, project is, scale up.
				} else {
					display_scale = 1; // Both editor and project runs in lowDPI mode, do not scale.
				}
			}
			screen_rect.position /= display_scale;
			screen_rect.size /= display_scale;
		}

		switch (window_placement) {
			case 0: { // top left
				placement.position = screen_rect.position;
			} break;
			case 1: { // centered
				placement.position = (screen_rect.position) + ((screen_rect.size - placement.size) / 2).floor();
			} break;
			case 2: { // custom pos
				Vector2 pos = EDITOR_GET("run/window_placement/rect_custom_position");
				pos += screen_rect.position;
				placement.position = pos;
			} break;
			case 3: { // force maximized
				placement.force_maximized = true;
				placement.position = (screen_rect.position) + ((screen_rect.size - placement.size) / 2).floor();
			} break;
			case 4: { // force fullscreen
				placement.force_fullscreen = true;
				placement.position = (screen_rect.position) + ((screen_rect.size - placement.size) / 2).floor();
			} break;
		}
	} else {
		// Unable to get screen info, skip setting position.
		switch (window_placement) {
			case 3: { // force maximized
				placement.force_maximized = true;
			} break;
			case 4: { // force fullscreen
				placement.force_fullscreen = true;
			} break;
		}
	}

#undef GET_CONFIG_WITH_OVERRIDE

	return placement;
}

EditorRun::EditorRun() {
	status = STATUS_STOP;
	running_scene = "";
}
