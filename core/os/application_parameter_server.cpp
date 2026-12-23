/**************************************************************************/
/*  application_parameter_server.cpp                                      */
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

#include "application_parameter_server.h"

#include "core/io/number_text.h"
#include "core/object/class_db.h"

namespace {

enum ValueRule {
	VALUE_NONE,
	VALUE_ALWAYS, // The engine takes the next word, whatever it is.
	VALUE_UNLESS_DASH, // The engine takes the next word if it does not start with a dash.
	VALUE_UNLESS_KNOWN, // The engine takes the next word, also with a dash. Its own parameters are used up before.
	VALUE_AFTER_EQUALS, // The engine only knows the form with `=`.
};

struct EngineParameter {
	const char *name;
	const char *short_name = nullptr;
	ApplicationParameter::ParameterKind kind = ApplicationParameter::KIND_ENGINE;
	ValueRule value_rule = VALUE_NONE;
	bool secret = false;
};

// One row per parameter that the engine reads, most of them in `main/main.cpp`, with the same conditions as there.
// A new parameter of the engine needs a row here, otherwise it counts as one of the game.
const EngineParameter ENGINE_PARAMETERS[] = {
	{ "help", "h" },
	{ "version" },
	{ "truely-version" },
	{ "verbose", "v" },
	{ "quiet", "q" },
	{ "no-header" },
	{ "audio-driver", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "audio-output-latency", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "text-driver", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "display-driver", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "rendering-method", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "rendering-driver", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "tablet-driver", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "fullscreen", "f" },
	{ "maximized", "m" },
	{ "windowed", "w" },
	{ "always-on-top", "t" },
	{ "single-window" },
	{ "resolution", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "screen", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "position", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "headless" },
	{ "gpu-index", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "gpu-validation" },
	{ "gpu-profile" },
	{ "generate-spirv-debug-info" },
	{ "clear-shader-cache" },
	{ "delta-smoothing", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "render-thread", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "accessibility", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "accessibility-driver", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "log-file", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "profiling" },
	{ "language", "l", ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "remote-fs", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "remote-fs-password", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS, true },
	{ "path", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "main-pack", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "scene", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_KNOWN },
	{ "script", "s", ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_KNOWN },
	{ "main-loop", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_KNOWN },
	{ "check-only" },
	{ "quit" },
	{ "quit-after", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "max-fps", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "frame-delay", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "time-scale", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "fixed-fps", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "disable-render-loop" },
	{ "disable-vsync" },
	{ "print-fps" },
	{ "write-movie", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "record-performance", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "record-performance-profile", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "performance-budget", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "benchmark" },
	{ "benchmark-file", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "debug", "d" },
	{ "disable-crash-handler" },
	{ "test" },
	{ "remote-debug", nullptr, ApplicationParameter::KIND_EDITOR, VALUE_ALWAYS },
	{ "editor-pid", nullptr, ApplicationParameter::KIND_EDITOR, VALUE_ALWAYS },
	{ "wid", nullptr, ApplicationParameter::KIND_EDITOR, VALUE_ALWAYS },
	{ "embedded", nullptr, ApplicationParameter::KIND_EDITOR, VALUE_NONE },
#ifndef XR_DISABLED
	{ "xr-mode", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
#endif
#ifdef DEBUG_ENABLED
	{ "breakpoints", "b", ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "skip-breakpoints" },
	{ "ignore-error-breaks" },
	{ "gpu-abort" },
	{ "debug-collisions" },
	{ "debug-paths" },
	{ "debug-navigation" },
	{ "debug-avoidance" },
	{ "debug-canvas-item-redraw" },
	{ "debug-stringnames" },
	{ "debug-mute-audio" },
	{ "user-dir", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
#endif
#if defined(DEBUG_ENABLED) || defined(DEV_ENABLED)
	{ "extra-gpu-memory-tracking" },
	{ "accurate-breadcrumbs" },
#endif
#ifdef DEBUG_ENABLED
	{ "streaming-assets-path", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_AFTER_EQUALS },
#endif
#ifdef TOOLS_ENABLED
	{ "editor", "e" },
	{ "project-manager", "p" },
	{ "recovery-mode" },
	{ "debug-server", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "single-threaded-scene" },
	{ "build-solutions" },
	{ "import" },
	{ "export-release", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_KNOWN },
	{ "export-debug", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_KNOWN },
	{ "export-pack", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_KNOWN },
	{ "export-patch", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_KNOWN },
	{ "export-pack-description", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_KNOWN },
	{ "patches", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "install-android-build-template" },
	{ "run-upgrade-tool" },
	{ "dump-gdextension-interface" },
	{ "dump-gdextension-interface-json" },
	{ "dump-extension-api" },
	{ "dump-extension-api-with-docs" },
	{ "validate-extension-api", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "doctool", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_DASH },
	{ "no-docbase" },
	{ "gdextension-docs" },
	{ "gdscript-docs", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "editor-pseudolocalization" },
	{ "lsp-port", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "dap-port", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "test-rd-support" },
	{ "test-rd-creation" },
	{ "generate-mono-glue", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
	{ "class-db-json", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_ALWAYS },
#ifndef DISABLE_DEPRECATED
	{ "export" },
	{ "convert-3to4", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_DASH },
	{ "validate-conversion-3to4", nullptr, ApplicationParameter::KIND_ENGINE, VALUE_UNLESS_DASH },
#endif
#endif
};

// The dashes count: the engine knows `-v` and `--verbose`, but not `--v` and `-verbose`.
const EngineParameter *_find_engine_parameter(const String &p_typed_name) {
	if (p_typed_name == "/?") {
		return &ENGINE_PARAMETERS[0]; // Another way to type `--help`.
	}
	const bool is_long = p_typed_name.begins_with("--");
	if (!is_long && !p_typed_name.begins_with("-")) {
		return nullptr;
	}
	const String name = p_typed_name.substr(is_long ? 2 : 1);
	for (const EngineParameter &parameter : ENGINE_PARAMETERS) {
		if (is_long ? name == parameter.name : (parameter.short_name && name == parameter.short_name)) {
			return &parameter;
		}
	}
	return nullptr;
}

bool _is_separator(const String &p_word) {
	return p_word == "--" || p_word == "++";
}

#ifdef WINDOWS_ENABLED
// cmd.exe does not know `\"`: for it, every double quote starts or ends a quoted part. Its own signs outside of one need a `^`.
String _escape_line(const String &p_line) {
	String result;
	bool is_quoted = false;
	for (int i = 0; i < p_line.length(); i++) {
		const char32_t character = p_line[i];
		if (character == '"') {
			is_quoted = !is_quoted;
		} else if (!is_quoted && String("&|<>^()").contains_char(character)) {
			result += '^';
		}
		result += character;
	}
	return result;
}
#else
String _escape_line(const String &p_line) {
	return p_line;
}
#endif

// The engine turns `%20` into a space in every word.
String _unescape(const String &p_word) {
	return p_word.replace("%20", " ");
}

// Whether the engine takes this word without a name for itself. It looks at the first one only, except for a project file.
bool _is_word_of_engine(const String &p_word, bool p_is_first, bool p_is_export) {
	if (p_word.ends_with("project.godot")) {
		return true;
	}
	if (!p_is_first || p_word.is_empty() || p_word.begins_with("-")) {
		return false;
	}
	if (p_is_export || p_word.begins_with("uid://")) {
		return true; // The file to export to, or the scene to start.
	}
	return p_word.ends_with(".scn") || p_word.ends_with(".tscn") || p_word.ends_with(".escn") || p_word.ends_with(".res") || p_word.ends_with(".tres");
}

} // namespace

ApplicationParameterServer *ApplicationParameterServer::singleton = nullptr;

Ref<ApplicationParameter> ApplicationParameterServer::_create_parameter(const String &p_name, const String &p_typed_name, ApplicationParameter::ParameterKind p_kind, bool p_after_separator) {
	Ref<ApplicationParameter> parameter;
	parameter.instantiate();
	parameter->name = p_name;
	parameter->typed_name = p_typed_name;
	parameter->kind = p_kind;
	parameter->after_separator = p_after_separator;
	return parameter;
}

void ApplicationParameterServer::_set_value(const Ref<ApplicationParameter> &p_parameter, const String &p_value, ApplicationParameter::ValueForm p_form) {
	p_parameter->value = p_value;
	p_parameter->value_form = p_form;
}

void ApplicationParameterServer::parse(const List<String> &p_words, LocalVector<Ref<ApplicationParameter>> &r_parameters) {
	r_parameters.clear();

	bool is_export = false;
#ifdef TOOLS_ENABLED
	for (const String &word : p_words) {
		const String stripped = word.strip_edges();
		if (_is_separator(stripped)) {
			break;
		}
		is_export = is_export || stripped.begins_with("--export-");
	}
#endif

	bool is_after_separator = false;
	bool is_first_word = true; // The engine did not see a word without a name yet.

	for (const List<String>::Element *E = p_words.front(); E; E = E->next()) {
		const String raw = _unescape(E->get());
		// The engine ignores white space around its own words. After the separator, every character belongs to the game.
		const String word = is_after_separator ? raw : _unescape(E->get().strip_edges());

		if (!is_after_separator) {
			if (_is_separator(word)) {
				is_after_separator = true;
				continue;
			}
#ifdef MACOS_ENABLED
			if (word.begins_with("-psn_")) { // The process number of the system, ignored by the engine.
				r_parameters.push_back(_create_parameter(word.substr(1), word, ApplicationParameter::KIND_ENGINE, false));
				continue;
			}
#endif

			const EngineParameter *known = _find_engine_parameter(word);
			if (known && known->value_rule != VALUE_AFTER_EQUALS) {
				Ref<ApplicationParameter> parameter = _create_parameter(known->name, word, known->kind, false);
				r_parameters.push_back(parameter);

				if (known->value_rule != VALUE_NONE && E->next()) {
					const String next = _unescape(E->next()->get().strip_edges());
					bool is_value = true;
					if (known->value_rule == VALUE_UNLESS_DASH) {
						is_value = !next.begins_with("-") && !_is_separator(next);
					} else if (known->value_rule == VALUE_UNLESS_KNOWN) {
						is_value = !_find_engine_parameter(next) && !_is_separator(next);
					}
					if (is_value) {
						_set_value(parameter, next, ApplicationParameter::VALUE_FORM_NEXT_WORD);
						E = E->next();
					}
				}

				if (parameter->name == "scene" && parameter->has_value()) {
					is_first_word = false; // The engine has its scene, a file is none any more.
				} else if (parameter->name == "export-pack-description" && parameter->has_value() && E->next()) {
					// The only one with two values: the preset and the file with the description.
					Ref<ApplicationParameter> description = _create_parameter(String(), String(), known->kind, false);
					_set_value(description, _unescape(E->next()->get().strip_edges()), ApplicationParameter::VALUE_FORM_NEXT_WORD);
					r_parameters.push_back(description);
					E = E->next();
				}
				continue;
			}
		}

		const int equals = word.find_char('=');
		const String typed_name = equals < 0 ? word : word.substr(0, equals);
		const String name = typed_name.lstrip("-");

		// A word without a name: a file, a negative number, or only dashes.
		if (!word.begins_with("-") || name.is_empty() || word.is_valid_float()) {
			const bool is_of_engine = !is_after_separator && _is_word_of_engine(word, is_first_word, is_export);
			Ref<ApplicationParameter> parameter = _create_parameter(String(), String(), is_of_engine ? ApplicationParameter::KIND_ENGINE : ApplicationParameter::KIND_GAME, is_after_separator);
			_set_value(parameter, is_of_engine ? word : raw, ApplicationParameter::VALUE_FORM_NEXT_WORD);
			r_parameters.push_back(parameter);
			if (!is_after_separator && !word.is_empty() && !word.begins_with("-") && !word.ends_with("project.godot")) {
				is_first_word = false;
			}
			continue;
		}

		Ref<ApplicationParameter> parameter = _create_parameter(name, typed_name, ApplicationParameter::KIND_GAME, is_after_separator);
		r_parameters.push_back(parameter);

		if (equals >= 0) {
			_set_value(parameter, raw.substr(raw.find_char('=') + 1), ApplicationParameter::VALUE_FORM_EQUALS);
			if (!is_after_separator) {
				const EngineParameter *known = _find_engine_parameter(typed_name);
				if (known && known->value_rule == VALUE_AFTER_EQUALS) {
					parameter->kind = known->kind;
				}
			}
			continue;
		}

		if (!E->next()) {
			continue;
		}

		const String next_raw = _unescape(E->next()->get());
		const String next = is_after_separator ? next_raw : _unescape(E->next()->get().strip_edges());
		if (next.begins_with("-") && !next.is_valid_float()) {
			continue;
		}
		if (!is_after_separator) {
			// What the engine uses is never the value of another parameter.
			if (_is_separator(next) || _find_engine_parameter(next) || _is_word_of_engine(next, is_first_word, is_export)) {
				continue;
			}
			if (!next.is_empty() && !next.begins_with("-")) {
				is_first_word = false;
			}
		}
		_set_value(parameter, next_raw, ApplicationParameter::VALUE_FORM_NEXT_WORD);
		E = E->next();
	}
}

void ApplicationParameterServer::set_start(const List<String> &p_words, const String &p_start_folder) {
	parse(p_words, parameters);
	start_folder = p_start_folder;
}

Ref<ApplicationParameter> ApplicationParameterServer::_find_last(const String &p_name, BitField<ApplicationParameter::ParameterKind> p_kinds) const {
	for (uint32_t i = parameters.size(); i > 0; i--) {
		const Ref<ApplicationParameter> &parameter = parameters[i - 1];
		if (p_kinds.has_flag(parameter->kind) && _has_name(parameter, p_name)) {
			return parameter;
		}
	}
	return Ref<ApplicationParameter>();
}

bool ApplicationParameterServer::_has_name(const Ref<ApplicationParameter> &p_parameter, const String &p_name) {
	const String name = p_name.lstrip("-");
	if (name.is_empty()) {
		return p_name.is_empty() && p_parameter->name.is_empty();
	}
	if (p_parameter->name == name) {
		return true;
	}
	if (p_parameter->kind == ApplicationParameter::KIND_GAME) {
		return false; // Only the engine has short names.
	}
	const EngineParameter *known = _find_engine_parameter("-" + name);
	return known && p_parameter->name == known->name;
}

Ref<ApplicationParameter> ApplicationParameterServer::get_parameter(const String &p_name, BitField<ApplicationParameter::ParameterKind> p_kinds) const {
	return _find_last(p_name, p_kinds);
}

TypedArray<ApplicationParameter> ApplicationParameterServer::get_parameters(BitField<ApplicationParameter::ParameterKind> p_kinds) const {
	TypedArray<ApplicationParameter> result;
	for (const Ref<ApplicationParameter> &parameter : parameters) {
		if (p_kinds.has_flag(parameter->kind)) {
			result.push_back(parameter);
		}
	}
	return result;
}

bool ApplicationParameterServer::has_parameter(const String &p_name, BitField<ApplicationParameter::ParameterKind> p_kinds) const {
	return _find_last(p_name, p_kinds).is_valid();
}

Variant ApplicationParameterServer::get_value(const String &p_name, const Variant &p_default_value, BitField<ApplicationParameter::ParameterKind> p_kinds) const {
	const Variant::Type type = p_default_value.get_type();
	ERR_FAIL_COND_V_MSG(type != Variant::NIL && type != Variant::STRING && type != Variant::INT && type != Variant::FLOAT && type != Variant::BOOL, p_default_value,
			vformat("The default value of the start parameter \"%s\" must be a String, int, float or bool, not %s.", p_name, Variant::get_type_name(type)));

	const Variant missing = type == Variant::NIL ? Variant(String()) : p_default_value;
	const Ref<ApplicationParameter> parameter = _find_last(p_name, p_kinds);
	if (parameter.is_null()) {
		return missing;
	}
	if (!parameter->has_value()) {
		return type == Variant::BOOL ? Variant(true) : missing;
	}

	// The warnings leave out the value, it may be a secret.
	const String &value = parameter->value;
	switch (type) {
		case Variant::INT: {
			if (value.is_valid_int() && NumberText::int_fits(value)) {
				return NumberText::to_int(value);
			}
			WARN_PRINT(vformat("The value of the start parameter \"%s\" is not a whole number. The default is used.", p_name));
			return missing;
		}
		case Variant::FLOAT: {
			double number = 0.0;
			if (value.is_valid_float() && NumberText::to_float(value, number)) {
				return number;
			}
			WARN_PRINT(vformat("The value of the start parameter \"%s\" is not a number. The default is used.", p_name));
			return missing;
		}
		case Variant::BOOL: {
			if (value == "true" || value == "1") {
				return true;
			}
			if (value == "false" || value == "0") {
				return false;
			}
			WARN_PRINT(vformat("The value of the start parameter \"%s\" is not true, false, 1 or 0. The default is used.", p_name));
			return missing;
		}
		default:
			return value;
	}
}

PackedStringArray ApplicationParameterServer::get_values(const String &p_name, BitField<ApplicationParameter::ParameterKind> p_kinds) const {
	PackedStringArray result;
	for (const Ref<ApplicationParameter> &parameter : parameters) {
		if (parameter->has_value() && p_kinds.has_flag(parameter->kind) && _has_name(parameter, p_name)) {
			result.push_back(parameter->value);
		}
	}
	return result;
}

String ApplicationParameterServer::quote_word(const String &p_word) {
#ifdef WINDOWS_ENABLED
	const String safe_characters = "_-./:=@%+\\";
#else
	const String safe_characters = "_-./:=@%+";
#endif
	bool is_safe = !p_word.is_empty() && p_word[0] != '='; // The shell of macOS looks for a program after a `=` in front.
	for (int i = 0; i < p_word.length() && is_safe; i++) {
		const char32_t character = p_word[i];
		is_safe = character > 127 || is_ascii_alphanumeric_char(character) || safe_characters.contains_char(character);
	}
	if (is_safe) {
		return p_word;
	}

#ifdef WINDOWS_ENABLED
	// The rules of `CommandLineToArgvW()`: a backslash is only special in front of a double quote, there it is doubled.
	String result = "\"";
	int backslashes = 0;
	for (int i = 0; i < p_word.length(); i++) {
		const char32_t character = p_word[i];
		if (character == '\\') {
			backslashes++;
		} else {
			if (character == '"') {
				result += String("\\").repeat(backslashes + 1);
			}
			backslashes = 0;
		}
		result += character;
	}
	return result + String("\\").repeat(backslashes) + "\"";
#else
	return "'" + p_word.replace("'", "'\\''") + "'";
#endif
}

bool ApplicationParameterServer::_is_hidden(const Ref<ApplicationParameter> &p_parameter, const PackedStringArray &p_hidden_names) {
	// By name only: a secret also stays one with a `=`, which the engine does not know.
	const EngineParameter *known = _find_engine_parameter("--" + p_parameter->name);
	if (known && known->secret) {
		return true;
	}
	for (const String &name : p_hidden_names) {
		if (_has_name(p_parameter, name)) {
			return true;
		}
	}
	return false;
}

PackedStringArray ApplicationParameterServer::_format(const LocalVector<Ref<ApplicationParameter>> &p_parameters, BitField<ApplicationParameter::ParameterKind> p_kinds, const String &p_start_folder, bool p_is_line, const PackedStringArray &p_hidden_names) {
	LocalVector<Ref<ApplicationParameter>> chosen;
	for (uint32_t i = 0; i < p_parameters.size(); i++) {
		const Ref<ApplicationParameter> &parameter = p_parameters[i];
		if (!p_kinds.has_flag(parameter->kind)) {
			continue;
		}
		uint32_t position = chosen.size();
		if (position > 0 && parameter->name.is_empty() && !parameter->after_separator && chosen[position - 1] != p_parameters[i - 1]) {
			// What stood in between is left out. In front of the switches, the word does not become the value of one.
			while (position > 0 && !chosen[position - 1]->has_value()) {
				position--;
			}
		}
		chosen.insert(position, parameter);
	}

	PackedStringArray words;
	String folder = p_start_folder;
	bool is_after_separator = false;
	for (const Ref<ApplicationParameter> &parameter : chosen) {
		if (parameter->after_separator && !is_after_separator) {
			is_after_separator = true;
			words.push_back("--");
		}

		String value = parameter->value;
		if (parameter->kind == ApplicationParameter::KIND_ENGINE && parameter->name == "path" && !value.is_empty() && !folder.is_empty()) {
			if (value.is_relative_path()) {
				value = folder.path_join(value).simplify_path();
			}
			folder = value; // The engine goes there at once, a second `--path` starts from it.
		} else if (parameter->kind == ApplicationParameter::KIND_ENGINE && parameter->name.is_empty() && value.ends_with("project.godot") && !folder.is_empty()) {
			if (value.is_relative_path()) {
				value = folder.path_join(value).simplify_path();
			}
			folder = value.get_base_dir(); // The engine goes there too, as with `--path`.
		}

		const bool is_hidden = p_is_line && parameter->has_value() && _is_hidden(parameter, p_hidden_names);
		String prefix = parameter->typed_name;
		if (parameter->value_form == ApplicationParameter::VALUE_FORM_EQUALS) {
			prefix += "=";
			if (is_hidden) {
				words.push_back(quote_word(prefix) + "***");
			} else {
				words.push_back(p_is_line ? quote_word(prefix + value) : prefix + value);
			}
			continue;
		}
		if (!prefix.is_empty()) {
			words.push_back(p_is_line ? quote_word(prefix) : prefix);
		}
		if (parameter->has_value()) {
			words.push_back(is_hidden ? String("***") : (p_is_line ? quote_word(value) : value));
		}
	}
	return words;
}

PackedStringArray ApplicationParameterServer::format_arguments(const LocalVector<Ref<ApplicationParameter>> &p_parameters, BitField<ApplicationParameter::ParameterKind> p_kinds, const String &p_start_folder) {
	return _format(p_parameters, p_kinds, p_start_folder, false, PackedStringArray());
}

String ApplicationParameterServer::format_command_line(const LocalVector<Ref<ApplicationParameter>> &p_parameters, BitField<ApplicationParameter::ParameterKind> p_kinds, const PackedStringArray &p_hidden_names, const String &p_start_folder) {
	return _escape_line(String(" ").join(_format(p_parameters, p_kinds, p_start_folder, true, p_hidden_names)));
}

String ApplicationParameterServer::join_command_line(const PackedStringArray &p_words) {
	PackedStringArray quoted_words;
	for (const String &word : p_words) {
		quoted_words.push_back(quote_word(word));
	}
	return _escape_line(String(" ").join(quoted_words));
}

PackedStringArray ApplicationParameterServer::to_arguments(BitField<ApplicationParameter::ParameterKind> p_kinds) const {
	return format_arguments(parameters, p_kinds, start_folder);
}

String ApplicationParameterServer::to_command_line(BitField<ApplicationParameter::ParameterKind> p_kinds, const PackedStringArray &p_hidden_names) const {
	return format_command_line(parameters, p_kinds, p_hidden_names, start_folder);
}

void ApplicationParameterServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_parameter", "name", "kinds"), &ApplicationParameterServer::get_parameter, DEFVAL(ApplicationParameter::KIND_ALL));
	ClassDB::bind_method(D_METHOD("get_parameters", "kinds"), &ApplicationParameterServer::get_parameters, DEFVAL(ApplicationParameter::KIND_ALL));
	ClassDB::bind_method(D_METHOD("has_parameter", "name", "kinds"), &ApplicationParameterServer::has_parameter, DEFVAL(ApplicationParameter::KIND_ALL));
	ClassDB::bind_method(D_METHOD("get_value", "name", "default_value", "kinds"), &ApplicationParameterServer::get_value, DEFVAL(Variant()), DEFVAL(ApplicationParameter::KIND_ALL));
	ClassDB::bind_method(D_METHOD("get_values", "name", "kinds"), &ApplicationParameterServer::get_values, DEFVAL(ApplicationParameter::KIND_ALL));
	ClassDB::bind_method(D_METHOD("to_arguments", "kinds"), &ApplicationParameterServer::to_arguments, DEFVAL(ApplicationParameter::KIND_GAME | ApplicationParameter::KIND_ENGINE));
	ClassDB::bind_method(D_METHOD("to_command_line", "kinds", "hidden_names"), &ApplicationParameterServer::to_command_line, DEFVAL(ApplicationParameter::KIND_GAME | ApplicationParameter::KIND_ENGINE), DEFVAL(PackedStringArray()));
}

ApplicationParameterServer::ApplicationParameterServer() {
	if (!singleton) { // The unit tests create their own ones.
		singleton = this;
	}
}

ApplicationParameterServer::~ApplicationParameterServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
