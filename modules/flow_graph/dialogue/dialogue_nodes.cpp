/**************************************************************************/
/*  dialogue_nodes.cpp                                                    */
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

#include "dialogue_nodes.h"

#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/text_insertion_server.h"
#include "core/string/translation_server.h"
#include "core/templates/hash_set.h"
#include "scene/main/subtitle_player.h"
#include "servers/subtitle/subtitle_server.h"

static TypedArray<FlowPort> _dialogue_flow_port(const StringName &p_name) {
	TypedArray<FlowPort> ports;
	ports.push_back(FlowPort::create_flow(p_name));
	return ports;
}

// DialogueOption.

void DialogueOption::set_port(const StringName &p_port) {
	port = p_port;
	emit_changed();
}

void DialogueOption::set_text(const String &p_text) {
	text = p_text;
	emit_changed();
}

void DialogueOption::set_condition(const String &p_condition) {
	condition = p_condition;
	parsed.unref();
	emit_changed();
}

void DialogueOption::set_once(bool p_once) {
	once = p_once;
	emit_changed();
}

bool DialogueOption::is_condition_met(const Ref<FlowBlackboard> &p_blackboard) const {
	if (condition.strip_edges().is_empty()) {
		return true;
	}
	PackedStringArray names;
	Array inputs;
	if (p_blackboard.is_valid()) {
		const Dictionary variables = p_blackboard->get_variables();
		const Array keys = variables.keys();
		for (int i = 0; i < keys.size(); i++) {
			names.push_back(keys[i]);
			inputs.push_back(variables[keys[i]]);
		}
	}
	if (parsed.is_null() || names != parsed_names) {
		parsed.instantiate();
		parsed_names = names;
		if (parsed->parse(condition, names) != OK) {
			const String error = parsed->get_error_text();
			parsed.unref();
			ERR_FAIL_V_MSG(false, vformat("DialogueOption: can't parse the condition \"%s\": %s", condition, error));
		}
	}
	// No base instance: the condition sees the variables and global functions only.
	const Variant result = parsed->execute(inputs, nullptr, true);
	return !parsed->has_execute_failed() && result.booleanize();
}

void DialogueOption::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_port", "port"), &DialogueOption::set_port);
	ClassDB::bind_method(D_METHOD("get_port"), &DialogueOption::get_port);
	ClassDB::bind_method(D_METHOD("set_text", "text"), &DialogueOption::set_text);
	ClassDB::bind_method(D_METHOD("get_text"), &DialogueOption::get_text);
	ClassDB::bind_method(D_METHOD("set_condition", "condition"), &DialogueOption::set_condition);
	ClassDB::bind_method(D_METHOD("get_condition"), &DialogueOption::get_condition);
	ClassDB::bind_method(D_METHOD("set_once", "once"), &DialogueOption::set_once);
	ClassDB::bind_method(D_METHOD("is_once"), &DialogueOption::is_once);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "port"), "set_port", "get_port");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text", PROPERTY_HINT_MULTILINE_TEXT), "set_text", "get_text");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "condition", PROPERTY_HINT_EXPRESSION), "set_condition", "get_condition");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "once"), "set_once", "is_once");
}

// DialogueLineNode.

String DialogueLineNode::translate_text(const String &p_text, const StringName &p_context, const StringName &p_channel, const Ref<FlowBlackboard> &p_blackboard, const StringName &p_count_variable, bool p_spoken) {
	if (p_text.is_empty()) {
		return String();
	}
	const Dictionary args = p_blackboard.is_valid() ? p_blackboard->get_variables() : Dictionary();
	TextInsertionServer *insertion = TextInsertionServer::get_singleton();
	// The plural count, resolved like a placeholder: the blackboard, then TextInsertionServer.
	int count = -1;
	if (p_count_variable != StringName()) {
		Variant value = args.get(p_count_variable, Variant());
		if (insertion != nullptr) {
			insertion->resolve_value(p_count_variable, args, value);
		}
		if (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) {
			count = (int)(int64_t)value;
		}
	}
	String raw = p_text;
	TranslationServer *translation_server = TranslationServer::get_singleton();
	if (translation_server != nullptr) {
		// The domain answers Godot's Translations and the TextLocalizationServer catalogs of the channel.
		const Ref<TranslationDomain> main_domain = translation_server->get_main_domain();
		const bool main_channel = p_channel == SNAME("interface");
		const Ref<TranslationDomain> domain = main_channel ? main_domain : translation_server->get_or_add_domain(p_channel);
		raw = count >= 0 ? String(domain->translate_plural(p_text, p_text, count, p_context)) : String(domain->translate(p_text, p_context));
		if (!main_channel && raw == p_text && main_domain->is_enabled()) {
			// Not in the channel: the project translations (Project Settings > Localization, the POT/PO workflow) are
			// loaded into the main domain. They are read for the channel's locale, then the fallback locale.
			const String channel_locale = domain->get_locale_override().is_empty() ? translation_server->get_locale() : domain->get_locale_override();
			for (const String &locale : { channel_locale, translation_server->get_fallback_locale() }) {
				const StringName message = count >= 0 ? main_domain->get_message_from_translations(locale, p_text, p_text, count, p_context) : main_domain->get_message_from_translations(locale, p_text, p_context);
				if (message != StringName()) {
					raw = message;
					break;
				}
			}
		}
	}
	if (insertion == nullptr) {
		return raw;
	}
	return insertion->insert(raw, args, p_spoken ? TextInsertionServer::ESCAPE_NONE : TextInsertionServer::ESCAPE_DEFAULT);
}

TypedArray<FlowPort> DialogueLineNode::_create_input_ports() const {
	return _dialogue_flow_port(SNAME("in"));
}

TypedArray<FlowPort> DialogueLineNode::_create_output_ports() const {
	return _dialogue_flow_port(SNAME("out"));
}

PackedStringArray DialogueLineNode::_get_default_inline_properties() const {
	return PackedStringArray({ "speaker", "text" });
}

PackedStringArray DialogueLineNode::_get_default_configuration_warnings() const {
	PackedStringArray warnings;
	if (text.strip_edges().is_empty()) {
		warnings.push_back(RTR("The line has no text."));
	}
	// A subtitle file times the line by itself (checked without loading it).
	if (advance_mode == ADVANCE_MODE_AFTER_VOICE && advance_delay <= 0.0 && get_voice_source() == VOICE_SOURCE_NONE && (subtitle_path.is_empty() || !ResourceLoader::exists(subtitle_path, "Subtitle"))) {
		warnings.push_back(RTR("The line has no voice and no advance delay: it continues after one frame."));
	}
	return warnings;
}

TypedArray<PackedStringArray> DialogueLineNode::_get_default_translatable_strings() const {
	// Entries: message id, context, plural id, comment. The comment tells translators who speaks and what to listen to.
	TypedArray<PackedStringArray> strings;
	if (!text.is_empty()) {
		PackedStringArray comment;
		if (speaker != StringName()) {
			comment.push_back("Speaker: " + String(speaker));
		}
		if (!voice_path.is_empty()) {
			// A readable path, not uid:// (an unknown uid stays as it is).
			const String voice = ResourceUID::ensure_path_nocheck(voice_path);
			comment.push_back("Voice: " + (voice.is_empty() ? voice_path : voice));
		}
		if (count_variable != StringName()) {
			comment.push_back("Plural by: " + String(count_variable));
		}
		// A plural line gets its text as plural id, so a PO made from the POT has msgid_plural and plural forms.
		strings.push_back(PackedStringArray({ text, translation_context, count_variable != StringName() ? text : String(), String("\n").join(comment) }));
	}
	return strings;
}

FlowGraphPlayback::EnterResult DialogueLineNode::_default_enter(FlowGraphPlayback *p_playback) const {
	if (advance_mode == ADVANCE_MODE_AFTER_VOICE) {
		p_playback->set_node_memory(0.0); // Seconds of `advance_delay` elapsed.
	}
	return FlowGraphPlayback::ENTER_RESULT_WAIT;
}

bool DialogueLineNode::_default_process_waiting(FlowGraphPlayback *p_playback, double p_delta) const {
	// FlowGraphPlayer holds the process time back while it voices the line, so the delay starts after the voice.
	const double elapsed = double(p_playback->get_node_memory()) + p_delta;
	p_playback->set_node_memory(elapsed);
	return elapsed >= advance_delay;
}

void DialogueLineNode::set_speaker(const StringName &p_speaker) {
	speaker = p_speaker;
	emit_changed();
}

void DialogueLineNode::set_text(const String &p_text) {
	text = p_text;
	emit_changed();
}

void DialogueLineNode::set_translation_context(const StringName &p_context) {
	translation_context = p_context;
	emit_changed();
}

void DialogueLineNode::set_voice_path(const String &p_path) {
	voice_path = p_path;
	emit_changed();
}

void DialogueLineNode::set_subtitle_path(const String &p_path) {
	subtitle_path = p_path;
	emit_changed();
}

void DialogueLineNode::set_portrait_path(const String &p_path) {
	portrait_path = p_path;
	emit_changed();
}

void DialogueLineNode::set_advance_mode(AdvanceMode p_mode) {
	ERR_FAIL_INDEX(p_mode, ADVANCE_MODE_MAX);
	advance_mode = p_mode;
	notify_property_list_changed();
	emit_changed();
}

void DialogueLineNode::set_advance_delay(double p_seconds) {
	advance_delay = MAX(p_seconds, 0.0);
	emit_changed();
}

void DialogueLineNode::set_count_variable(const StringName &p_variable) {
	count_variable = p_variable;
	emit_changed();
}

Ref<DialogueSpeaker> DialogueLineNode::find_speaker() const {
	const SubtitleServer *server = SubtitleServer::get_singleton();
	return server != nullptr && speaker != StringName() ? server->get_speakers()->get_speaker(speaker) : Ref<DialogueSpeaker>();
}

DialogueLineNode::VoiceSource DialogueLineNode::get_voice_source() const {
	if (!voice_path.is_empty()) {
		return VOICE_SOURCE_STREAM;
	}
	const Ref<DialogueSpeaker> known = find_speaker();
	return known.is_valid() && known->get_tts_persona().is_valid() ? VOICE_SOURCE_TTS : VOICE_SOURCE_NONE;
}

Ref<AudioStream> DialogueLineNode::load_voice() const {
	// The `audio` locale picks the file through ResourceLocalizationServer.
	return voice_path.is_empty() ? Ref<AudioStream>() : Ref<AudioStream>(ResourceLoader::load(voice_path, "AudioStream"));
}

String DialogueLineNode::get_translated_text(const Ref<FlowBlackboard> &p_blackboard) const {
	return translate_text(text, translation_context, SNAME(TEXT_CHANNEL), p_blackboard, count_variable);
}

String DialogueLineNode::get_translated_speaker_name() const {
	const Ref<DialogueSpeaker> known = find_speaker();
	return known.is_valid() ? known->get_translated_name() : String(speaker);
}

Ref<Subtitle> DialogueLineNode::to_subtitle(double p_duration) const {
	// The raw key or sentence with auto_translate on: SubtitleServer translates it in the subtitles channel when it is
	// shown, and a saved subtitle file keeps the source text. A negative duration is the voice length, if known.
	double duration = p_duration;
	if (duration < 0.0) {
		const Ref<AudioStream> voice = load_voice();
		duration = voice.is_valid() ? voice->get_length() : 0.0;
	}
	Ref<SubtitleSegment> segment;
	segment.instantiate();
	segment->set_start_time(0.0);
	segment->set_end_time(duration);
	segment->set_text(text);
	segment->set_kind(SubtitleSegment::KIND_DIALOG);
	segment->set_speaker(speaker);
	segment->set_translation_context(translation_context);
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	subtitle->add_segment(segment);
	subtitle->set_auto_translate(true);
	return subtitle;
}

Ref<Subtitle> DialogueLineNode::load_subtitle() const {
	// Through the ResourceLoader, so translation remaps apply and loaded subtitles are shared.
	String path;
	if (!voice_path.is_empty()) {
		const Ref<AudioStream> voice = load_voice();
		path = voice.is_valid() ? SubtitlePlayer::get_stream_subtitle_path(voice.ptr()) : String();
	}
	for (int i = 0; i < 2; i++) {
		if (!path.is_empty()) {
			const Ref<Subtitle> loaded = ResourceLoader::load(path, "Subtitle");
			if (loaded.is_valid()) {
				return loaded;
			}
		}
		path = subtitle_path;
	}
	return to_subtitle();
}

void DialogueLineNode::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "speaker") {
		SubtitleServer::add_speaker_id_hint(p_property);
	} else if (p_property.name == "advance_delay" && advance_mode != ADVANCE_MODE_AFTER_VOICE) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void DialogueLineNode::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_speaker", "speaker"), &DialogueLineNode::set_speaker);
	ClassDB::bind_method(D_METHOD("get_speaker"), &DialogueLineNode::get_speaker);
	ClassDB::bind_method(D_METHOD("set_text", "text"), &DialogueLineNode::set_text);
	ClassDB::bind_method(D_METHOD("get_text"), &DialogueLineNode::get_text);
	ClassDB::bind_method(D_METHOD("set_translation_context", "context"), &DialogueLineNode::set_translation_context);
	ClassDB::bind_method(D_METHOD("get_translation_context"), &DialogueLineNode::get_translation_context);
	ClassDB::bind_method(D_METHOD("set_voice_path", "path"), &DialogueLineNode::set_voice_path);
	ClassDB::bind_method(D_METHOD("get_voice_path"), &DialogueLineNode::get_voice_path);
	ClassDB::bind_method(D_METHOD("set_subtitle_path", "path"), &DialogueLineNode::set_subtitle_path);
	ClassDB::bind_method(D_METHOD("get_subtitle_path"), &DialogueLineNode::get_subtitle_path);
	ClassDB::bind_method(D_METHOD("set_portrait_path", "path"), &DialogueLineNode::set_portrait_path);
	ClassDB::bind_method(D_METHOD("get_portrait_path"), &DialogueLineNode::get_portrait_path);
	ClassDB::bind_method(D_METHOD("set_advance_mode", "mode"), &DialogueLineNode::set_advance_mode);
	ClassDB::bind_method(D_METHOD("get_advance_mode"), &DialogueLineNode::get_advance_mode);
	ClassDB::bind_method(D_METHOD("set_advance_delay", "seconds"), &DialogueLineNode::set_advance_delay);
	ClassDB::bind_method(D_METHOD("get_advance_delay"), &DialogueLineNode::get_advance_delay);
	ClassDB::bind_method(D_METHOD("set_count_variable", "variable"), &DialogueLineNode::set_count_variable);
	ClassDB::bind_method(D_METHOD("get_count_variable"), &DialogueLineNode::get_count_variable);
	ClassDB::bind_method(D_METHOD("get_voice_source"), &DialogueLineNode::get_voice_source);
	ClassDB::bind_method(D_METHOD("load_voice"), &DialogueLineNode::load_voice);
	ClassDB::bind_method(D_METHOD("get_translated_text", "blackboard"), &DialogueLineNode::get_translated_text, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("get_translated_speaker_name"), &DialogueLineNode::get_translated_speaker_name);
	ClassDB::bind_method(D_METHOD("to_subtitle", "duration"), &DialogueLineNode::to_subtitle, DEFVAL(-1.0));
	ClassDB::bind_method(D_METHOD("load_subtitle"), &DialogueLineNode::load_subtitle);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "speaker"), "set_speaker", "get_speaker");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text", PROPERTY_HINT_MULTILINE_TEXT), "set_text", "get_text");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "translation_context"), "set_translation_context", "get_translation_context");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "count_variable"), "set_count_variable", "get_count_variable");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "voice_path", PROPERTY_HINT_FILE, "*.ogg,*.mp3,*.wav,*.aif,*.aiff,*.aifc,*.opus,*.tres,*.res"), "set_voice_path", "get_voice_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "subtitle_path", PROPERTY_HINT_FILE, "*.srt,*.vtt"), "set_subtitle_path", "get_subtitle_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "portrait_path", PROPERTY_HINT_FILE, "*.png,*.jpg,*.jpeg,*.webp,*.svg,*.ktx,*.tres,*.res"), "set_portrait_path", "get_portrait_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "advance_mode", PROPERTY_HINT_ENUM, "Input,After Voice"), "set_advance_mode", "get_advance_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "advance_delay", PROPERTY_HINT_RANGE, "0,60,0.01,or_greater,suffix:s"), "set_advance_delay", "get_advance_delay");

	BIND_ENUM_CONSTANT(VOICE_SOURCE_NONE);
	BIND_ENUM_CONSTANT(VOICE_SOURCE_STREAM);
	BIND_ENUM_CONSTANT(VOICE_SOURCE_TTS);
	BIND_ENUM_CONSTANT(VOICE_SOURCE_MAX);
	BIND_ENUM_CONSTANT(ADVANCE_MODE_INPUT);
	BIND_ENUM_CONSTANT(ADVANCE_MODE_AFTER_VOICE);
	BIND_ENUM_CONSTANT(ADVANCE_MODE_MAX);
}

// DialogueChoiceNode.

void DialogueChoiceNode::_options_changed() {
	notify_ports_changed();
}

int DialogueChoiceNode::_find_option(const StringName &p_port) const {
	for (int i = 0; i < options.size(); i++) {
		if (options[i].is_valid() && get_option_port(i) == p_port) {
			return i;
		}
	}
	return -1;
}

StringName DialogueChoiceNode::get_option_port(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, options.size(), StringName());
	const Ref<DialogueOption> &option = options[p_index];
	return (option.is_valid() && !option->get_port().is_empty()) ? option->get_port() : StringName("option_" + itos(p_index));
}

TypedArray<FlowPort> DialogueChoiceNode::_create_input_ports() const {
	return _dialogue_flow_port(SNAME("in"));
}

TypedArray<FlowPort> DialogueChoiceNode::_create_output_ports() const {
	TypedArray<FlowPort> ports;
	for (int i = 0; i < options.size(); i++) {
		if (options[i].is_valid()) {
			const Ref<FlowPort> port = FlowPort::create_flow(get_option_port(i));
			port->set_label(options[i]->get_text());
			ports.push_back(port);
		}
	}
	return ports;
}

PackedStringArray DialogueChoiceNode::_get_default_configuration_warnings() const {
	PackedStringArray warnings;
	bool fallback = false;
	HashSet<StringName> ports;
	for (int i = 0; i < options.size(); i++) {
		if (options[i].is_null()) {
			continue;
		}
		if (ports.has(get_option_port(i))) {
			warnings.push_back(vformat(RTR("Two options use the port '%s'."), get_option_port(i)));
		}
		ports.insert(get_option_port(i));
		fallback = fallback || (options[i]->get_condition().strip_edges().is_empty() && !options[i]->is_once());
	}
	if (ports.is_empty()) {
		warnings.push_back(RTR("The choice has no options."));
	} else if (!fallback) {
		warnings.push_back(RTR("Every option has a condition or is shown once: the dialogue can get stuck when none is available."));
	}
	return warnings;
}

TypedArray<PackedStringArray> DialogueChoiceNode::_get_default_translatable_strings() const {
	TypedArray<PackedStringArray> strings;
	for (const Ref<DialogueOption> &option : options) {
		if (option.is_valid() && !option->get_text().is_empty()) {
			strings.push_back(PackedStringArray({ option->get_text(), translation_context, String(), "Dialogue option" }));
		}
	}
	return strings;
}

StringName DialogueChoiceNode::_default_choose_exit(FlowGraphPlayback *p_playback) const {
	const TypedArray<FlowExit> exits = _default_get_available_exits(p_playback);
	for (int i = 0; i < exits.size(); i++) {
		const Ref<FlowExit> flow_exit = exits[i];
		if (flow_exit->is_enabled()) {
			return flow_exit->get_port();
		}
	}
	return StringName();
}

TypedArray<FlowExit> DialogueChoiceNode::_default_get_available_exits(FlowGraphPlayback *p_playback) const {
	const PackedStringArray taken = p_playback->get_node_memory();
	TypedArray<FlowExit> exits;
	for (int i = 0; i < options.size(); i++) {
		const Ref<DialogueOption> &option = options[i];
		if (option.is_null()) {
			continue;
		}
		Ref<FlowExit> flow_exit;
		flow_exit.instantiate();
		flow_exit->set_port(get_option_port(i));
		flow_exit->set_label(DialogueLineNode::translate_text(option->get_text(), translation_context, SNAME("interface"), p_playback->get_blackboard()));
		flow_exit->set_enabled(!(option->is_once() && taken.has(get_option_port(i))) && option->is_condition_met(p_playback->get_blackboard()));
		exits.push_back(flow_exit);
	}
	return exits;
}

void DialogueChoiceNode::_default_exit(FlowGraphPlayback *p_playback, const StringName &p_port) const {
	const int index = _find_option(p_port);
	if (index >= 0 && options[index]->is_once()) {
		PackedStringArray taken = p_playback->get_node_memory();
		if (!taken.has(p_port)) {
			taken.push_back(p_port);
			p_playback->set_node_memory(taken);
		}
	}
}

void DialogueChoiceNode::set_options(const TypedArray<DialogueOption> &p_options) {
	const Callable callback = callable_mp(this, &DialogueChoiceNode::_options_changed);
	for (const Ref<DialogueOption> &option : options) {
		if (option.is_valid()) {
			option->disconnect_changed(callback);
		}
	}
	options.clear();
	for (int i = 0; i < p_options.size(); i++) {
		const Ref<DialogueOption> option = p_options[i];
		options.push_back(option);
		if (option.is_valid()) {
			option->connect_changed(callback);
		}
	}
	notify_ports_changed();
}

TypedArray<DialogueOption> DialogueChoiceNode::get_options() const {
	TypedArray<DialogueOption> result;
	for (const Ref<DialogueOption> &option : options) {
		result.push_back(option);
	}
	return result;
}

void DialogueChoiceNode::set_translation_context(const StringName &p_context) {
	translation_context = p_context;
	emit_changed();
}

void DialogueChoiceNode::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_options", "options"), &DialogueChoiceNode::set_options);
	ClassDB::bind_method(D_METHOD("get_options"), &DialogueChoiceNode::get_options);
	ClassDB::bind_method(D_METHOD("set_translation_context", "context"), &DialogueChoiceNode::set_translation_context);
	ClassDB::bind_method(D_METHOD("get_translation_context"), &DialogueChoiceNode::get_translation_context);
	ClassDB::bind_method(D_METHOD("get_option_port", "index"), &DialogueChoiceNode::get_option_port);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "options", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("DialogueOption")), "set_options", "get_options");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "translation_context"), "set_translation_context", "get_translation_context");
}
