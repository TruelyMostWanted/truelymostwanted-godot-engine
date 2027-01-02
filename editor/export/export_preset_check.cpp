/**************************************************************************/
/*  export_preset_check.cpp                                               */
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

#include "export_preset_check.h"

#include "editor/export/editor_export_platform.h"
#include "editor/export/editor_export_preset.h"
#include "editor/import/resource_importer_texture_settings.h"

#ifndef ANDROID_ENABLED
#include "editor/export/android_sdk_manager.h"
#endif

bool ExportProblem::operator==(const ExportProblem &p_other) const {
	return text == p_other.text && blocking == p_other.blocking && action == p_other.action && action_text == p_other.action_text && target == p_other.target;
}

void ExportPresetCheck::_add(const ExportProblem &p_problem) {
	Vector<ExportProblem> &list = p_problem.blocking ? problems : hints;
	if (!list.has(p_problem)) {
		list.push_back(p_problem);
	}
}

void ExportPresetCheck::_add_tools(const Ref<EditorExportPreset> &p_preset) {
	for (const EditorExportPlatform::MissingTool &tool : p_preset->get_platform()->get_missing_tools(p_preset)) {
		ExportProblem problem;
		problem.text = tool.message.ends_with(":") ? tool.message.trim_suffix(":") + "." : tool.message;
		problem.action = ExportProblem::ACTION_INSTALL_TOOL;
		problem.action_text = tool.action;
		problem.target = tool.id;
		_add(problem);
		templates_missing = templates_missing || tool.id == SNAME("template");
	}
}

void ExportPresetCheck::_add_templates(const Vector<String> &p_files) {
	if (!templates_missing && p_files.is_empty()) {
		return;
	}
	// However many files are missing: one installation brings them all.
	ExportProblem problem;
	problem.text = TTR("Export templates for this platform are missing:") + " " + String(", ").join(p_files);
	if (p_files.is_empty()) {
		problem.text = TTR("Export templates for this platform are missing.");
	}
	problem.blocking = templates_missing;
	problem.action = ExportProblem::ACTION_MANAGE_TEMPLATES;
	problem.action_text = TTR("Manage Export Templates");
	_add(problem);
}

void ExportPresetCheck::_add_android_sdk(const Ref<EditorExportPreset> &p_preset, Vector<String> &r_lines) {
#ifndef ANDROID_ENABLED
	if (exportable || !p_preset->get_platform()->is_class("EditorExportPlatformAndroid")) {
		return;
	}
	String text;
	const bool java_ready = AndroidSDKManager::is_java_sdk_setup(&text);
	const bool android_ready = AndroidSDKManager::is_android_sdk_setup(&text);
	if (java_ready && android_ready) {
		return;
	}

	// The check of the platform has the same lines. Here they are one problem, because one setup solves it.
	Vector<String> sdk_lines;
	for (const String &part : text.split("\n", false)) {
		const String line = part.strip_edges();
		sdk_lines.push_back(line);
		r_lines.erase(line);
	}

	ExportProblem problem;
	problem.text = String(" ").join(sdk_lines);
	problem.action = ExportProblem::ACTION_SETUP_ANDROID;
	if (!java_ready && !android_ready) {
		problem.action_text = TTR("Setup Android Build");
	} else if (!java_ready) {
		problem.action_text = TTR("Setup Java SDK");
	} else {
		problem.action_text = TTR("Setup Android SDK");
	}
	_add(problem);
#endif
}

// Debug and release have a template and a keystore each, and one of the two is enough for the platform.
bool ExportPresetCheck::_can_do_without(const Ref<EditorExportPreset> &p_preset, const Vector<String> &p_lines, const StringName &p_option, bool p_templates_missing) {
	if (p_option == SNAME("custom_template/debug") || p_option == SNAME("custom_template/release")) {
		// Only the web with C# needs every template that is set.
		return !p_templates_missing && !(p_preset->get_platform()->is_class("EditorExportPlatformWeb") && EditorExportPlatform::is_csharp_project());
	}
	if (p_option == SNAME("keystore/debug")) {
		// The platform says nothing about a release keystore that is not set.
		const String keystore = p_preset->get_or_env("keystore/release", "GODOT_ANDROID_KEYSTORE_RELEASE_PATH");
		return !keystore.is_empty() && !p_lines.has(TTR("Release keystore incorrectly configured in the export preset."));
	}
	if (p_option == SNAME("keystore/release")) {
		return !p_lines.has(TTR("Debug keystore not configured in the Editor Settings nor in the preset.")) && !p_lines.has(TTR("Debug keystore incorrectly configured in the export preset."));
	}
	return false;
}

void ExportPresetCheck::_add_lines(const Ref<EditorExportPreset> &p_preset, const Vector<String> &p_lines) {
	if (p_lines.is_empty()) {
		return;
	}

	// Lines of our platforms that are about one option, but are no warning of this option.
	struct KnownLine {
		String text;
		StringName option;
		bool one_of_two = false; // The other one of debug and release can be enough.
	};
	const KnownLine known_lines[] = {
		{ TTR("Custom debug template not found."), "custom_template/debug", true },
		{ TTR("Custom release template not found."), "custom_template/release", true },
		{ TTR("A texture format must be selected to export the project. Please select at least one texture format."), "texture_format/s3tc_bptc" },
		{ TTR("Custom Android source template not found."), "gradle_build/android_source_template" },
		{ TTR("Either Debug Keystore, Debug User AND Debug Password settings must be configured OR none of them."), "keystore/debug" },
		{ TTR("Debug keystore not configured in the Editor Settings nor in the preset."), "keystore/debug", true },
		{ TTR("Debug keystore incorrectly configured in the export preset."), "keystore/debug", true },
		{ TTR("Either Release Keystore, Release User AND Release Password settings must be configured OR none of them."), "keystore/release" },
		{ TTR("Release keystore incorrectly configured in the export preset."), "keystore/release", true },
		{ TTR("Camera module enabled, but camera usage description is not set."), "privacy/camera_usage_description" },
		{ TTR("Invalid additional PList content: ").strip_edges(), "application/additional_plist_content" },
	};
	// These lines never stop an export. A placeholder stands for any text.
	const String known_hints[] = {
		TTR("Exporting to Android when using C#/.NET is experimental."),
		TTR("Exporting to an Apple Embedded platform when using C#/.NET is experimental."),
		TTR("Warning: Notarization is disabled. The exported project will be blocked by Gatekeeper if it's downloaded from an unknown source."),
		TTR("Metal renderer require iOS 14+."),
		TTR("Code signing is disabled. The exported project will not run on Macs with enabled Gatekeeper and Apple Silicon powered Macs."),
		TTR("Code signing: Using ad-hoc signature. The exported project will be blocked by Gatekeeper"),
		TTR("Export Debug Symbols is set, but no export template .debugsymbols nor .debugsymbols.zip found for: %s"),
		TTR("Mismatching custom debug export template executable architecture: found \"%s\", expected \"%s\"."),
		TTR("Mismatching custom release export template executable architecture: found \"%s\", expected \"%s\"."),
		TTR("Unable to determine the C# project's TFM, it may be incompatible. The export template only supports '%s'. Make sure the project targets '%s' or consider using gradle builds instead."),
		TTR("\"Use Gradle Build\" is required for transparent background on Android"),
		TTR("\"Target SDK\" %d is higher than the default version %d. This may work, but wasn't tested and may be unstable."),
		TTR("The \"%s\" renderer is designed for Desktop devices, and is not suitable for Android devices."),
		TTR("\"Min SDK\" should be greater or equal to %d for the \"%s\" renderer."),
		TTR("The project name does not meet the requirement for the package name format and will be updated to \"%s\". Please explicitly specify the package name if needed."),
	};

	struct OptionWarning {
		String text;
		StringName option;
		bool required = false;
	};
	LocalVector<OptionWarning> warnings;
	const Ref<EditorExportPlatform> platform = p_preset->get_platform();
	List<EditorExportPlatform::ExportOption> options;
	platform->get_export_options(&options);
	for (const EditorExportPlatform::ExportOption &E : options) {
		const String warning = platform->get_export_option_warning(p_preset.ptr(), E.option.name).strip_edges();
		if (!warning.is_empty()) {
			warnings.push_back({ warning, E.option.name, E.required });
		}
	}

	for (const String &line : p_lines) {
		ExportProblem problem;
		problem.text = line;
		problem.blocking = !exportable;
		for (const KnownLine &known : known_lines) {
			if (line.begins_with(known.text)) {
				problem.target = known.option;
				problem.blocking = problem.blocking && !(known.one_of_two && _can_do_without(p_preset, p_lines, known.option, templates_missing));
				break;
			}
		}
		for (const OptionWarning &warning : warnings) {
			if (line.begins_with(warning.text)) {
				problem.target = warning.option;
				// A platform adds the bare warning of an option it can do without, and goes on.
				problem.blocking = problem.blocking && (warning.required || line != warning.text);
				break;
			}
		}
		for (const String &hint : known_hints) {
			problem.blocking = problem.blocking && !line.match(hint.replace("%s", "*").replace("%d", "*"));
		}
		if (p_preset->get_properties().has(problem.target)) {
			problem.action = ExportProblem::ACTION_SHOW_OPTION;
			problem.action_text = TTR("Show Option");
		}
		_add(problem);
	}
}

bool ExportPresetCheck::_texture_format_blocks(const Ref<EditorExportPreset> &p_preset, bool p_mobile) {
	const Ref<EditorExportPlatform> platform = p_preset->get_platform();
	if (platform->is_class("EditorExportPlatformPC")) {
		return false;
	}
	return p_mobile || !platform->is_class("EditorExportPlatformWeb");
}

void ExportPresetCheck::_add_texture_formats(const Ref<EditorExportPreset> &p_preset) {
	const RBSet<String> features = get_features(p_preset);
	for (const bool mobile : { false, true }) {
		const bool needed = mobile ? (features.has("etc2") || features.has("astc")) : (features.has("s3tc") || features.has("bptc"));
		const bool imported = mobile ? ResourceImporterTextureSettings::should_import_etc2_astc() : ResourceImporterTextureSettings::should_import_s3tc_bptc();
		if (!needed || imported) {
			continue;
		}
		const String format = mobile ? "ETC2/ASTC" : "S3TC/BPTC";
		ExportProblem problem;
		problem.text = vformat(TTR("Target platform requires '%s' texture compression. Enable 'Import %s' to fix."), format, format.replace_char('/', ' '));
		problem.blocking = !exportable && _texture_format_blocks(p_preset, mobile);
		problem.action = ExportProblem::ACTION_SHOW_PROJECT_SETTING;
		problem.action_text = TTR("Show Project Setting");
		problem.target = mobile ? "rendering/textures/vram_compression/import_etc2_astc" : "rendering/textures/vram_compression/import_s3tc_bptc";
		_add(problem);
	}
}

void ExportPresetCheck::_finish() {
	if (!exportable && problems.is_empty()) {
		// The platform says no, so a preset never looks as if nothing was wrong.
		ExportProblem problem;
		problem.text = TTR("This preset cannot be exported. The platform does not say why.");
		_add(problem);
	}
	problems.append_array(hints);
	hints.clear();
}

ExportPresetCheck ExportPresetCheck::run(const Ref<EditorExportPreset> &p_preset) {
	ExportPresetCheck check;
	ERR_FAIL_COND_V(p_preset.is_null(), check);
	const Ref<EditorExportPlatform> platform = p_preset->get_platform();

	String text;
	check.exportable = platform->can_export(p_preset, text, check.templates_missing);
	check.path_set = !p_preset->get_export_path().is_empty();

	// The text of a plugin is one hint, however many lines it has. It often ends without a line break.
	Vector<String> plugin_warnings;
	for (const String &warning : platform->get_plugin_configuration_warnings(p_preset)) {
		const int position = text.find(warning);
		if (position >= 0) {
			text = text.left(position) + "\n" + text.substr(position + warning.length());
			plugin_warnings.push_back(warning.strip_edges());
		}
	}

	const String template_line = TTR("No export template found at the expected path:");
	Vector<String> template_files;
	Vector<String> lines;
	bool path_follows = false;
	for (const String &part : text.split("\n", false)) {
		const String line = part.strip_edges();
		if (path_follows) {
			path_follows = false;
			template_files.push_back(line.get_file());
		} else if (line == template_line) {
			path_follows = true;
		} else if (!line.is_empty() && !lines.has(line)) {
			lines.push_back(line);
		}
	}

	check._add_templates(template_files);
	check._add_tools(p_preset);
	check._add_android_sdk(p_preset, lines);
	check._add_lines(p_preset, lines);
	check._add_texture_formats(p_preset);
	for (const String &warning : plugin_warnings) {
		ExportProblem problem;
		problem.text = warning;
		problem.blocking = false;
		check._add(problem);
	}
	check._finish();
	return check;
}

RBSet<String> ExportPresetCheck::get_features(const Ref<EditorExportPreset> &p_preset) {
	List<String> tags;
	p_preset->get_platform()->get_platform_features(&tags);
	p_preset->get_platform()->get_preset_features(p_preset, &tags);

	RBSet<String> features;
	for (const String &tag : tags) {
		features.insert(tag);
	}
	for (const String &part : p_preset->get_custom_features().split(",")) {
		const String tag = part.strip_edges();
		if (!tag.is_empty()) {
			features.insert(tag);
		}
	}
#ifdef REAL_T_IS_DOUBLE
	features.insert("double");
#else
	features.insert("single");
#endif // REAL_T_IS_DOUBLE
	return features;
}

ExportPresetCheck::State ExportPresetCheck::get_state() const {
	if (!exportable) {
		return STATE_PROBLEMS;
	}
	return path_set ? STATE_READY : STATE_NO_PATH;
}

int ExportPresetCheck::get_blocking_count() const {
	int count = 0;
	for (const ExportProblem &problem : problems) {
		count += problem.blocking ? 1 : 0;
	}
	return count;
}

String ExportPresetCheck::get_blocking_text() const {
	Vector<String> lines;
	for (const ExportProblem &problem : problems) {
		if (problem.blocking) {
			lines.push_back(problem.text);
		}
	}
	return String("\n").join(lines);
}
