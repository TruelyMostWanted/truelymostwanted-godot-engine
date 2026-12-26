/**************************************************************************/
/*  register_server_types.cpp                                             */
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

#include "register_server_types.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/resource_own_formats.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "servers/audio/audio_effect.h"
#include "servers/audio/audio_frame.h"
#include "servers/audio/audio_server.h"
#include "servers/audio/effects/audio_effect_amplify.h"
#include "servers/audio/effects/audio_effect_capture.h"
#include "servers/audio/effects/audio_effect_chorus.h"
#include "servers/audio/effects/audio_effect_compressor.h"
#include "servers/audio/effects/audio_effect_delay.h"
#include "servers/audio/effects/audio_effect_distortion.h"
#include "servers/audio/effects/audio_effect_eq.h"
#include "servers/audio/effects/audio_effect_filter.h"
#include "servers/audio/effects/audio_effect_hard_limiter.h"
#include "servers/audio/effects/audio_effect_panner.h"
#include "servers/audio/effects/audio_effect_phaser.h"
#include "servers/audio/effects/audio_effect_pitch_shift.h"
#include "servers/audio/effects/audio_effect_record.h"
#include "servers/audio/effects/audio_effect_reverb.h"
#include "servers/audio/effects/audio_effect_spectrum_analyzer.h"
#include "servers/audio/effects/audio_effect_stereo_enhance.h"
#include "servers/camera/camera_feed.h"
#include "servers/camera/camera_server.h"
#include "servers/color_tokens/color_token_server.h"
#include "servers/color_tokens/color_tokens.h"
#include "servers/debugger/servers_debugger.h"
#include "servers/device_notification/device_notification_server.h"
#include "servers/display/accessibility_server.h"
#include "servers/display/display_server.h"
#include "servers/display/native_menu.h"
#include "servers/movie_writer/clip_writer_gif.h"
#include "servers/movie_writer/movie_writer.h"
#include "servers/movie_writer/movie_writer_gif.h"
#include "servers/movie_writer/movie_writer_pngwav.h"
#ifdef RD_ENABLED
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_data_rd.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_device_binds.h"
#endif // RD_ENABLED
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/shader_include_db.h"
#include "servers/rendering/shader_types.h"
#include "servers/rendering/storage/render_data.h"
#include "servers/rendering/storage/render_data_extension.h"
#include "servers/rendering/storage/render_scene_buffers.h"
#include "servers/rendering/storage/render_scene_data.h"
#include "servers/settings/accessibility_color_scheme.h"
#include "servers/settings/accessibility_settings.h"
#include "servers/settings/accessibility_settings_server.h"
#include "servers/settings/audio_bus_settings_server.h"
#include "servers/settings/audio_device_settings_server.h"
#include "servers/settings/audio_settings.h"
#include "servers/settings/camera_3d_settings.h"
#include "servers/settings/camera_3d_settings_server.h"
#include "servers/settings/engine_settings.h"
#include "servers/settings/engine_settings_server.h"
#include "servers/settings/graphics_preset.h"
#include "servers/settings/graphics_preset_settings.h"
#include "servers/settings/graphics_preset_settings_server.h"
#include "servers/settings/input_action_rebinder.h"
#include "servers/settings/input_map_settings_server.h"
#include "servers/settings/input_settings.h"
#include "servers/settings/input_settings_server.h"
#include "servers/settings/language_settings.h"
#include "servers/settings/language_settings_server.h"
#include "servers/settings/record_settings_server.h"
#include "servers/settings/render_effect_settings.h"
#include "servers/settings/render_effect_settings_server.h"
#include "servers/settings/render_quality_settings.h"
#include "servers/settings/render_quality_settings_server.h"
#include "servers/settings/settings_server.h"
#include "servers/settings/settings_server_manager.h"
#include "servers/settings/shadow_settings.h"
#include "servers/settings/shadow_settings_server.h"
#include "servers/settings/texture_settings.h"
#include "servers/settings/texture_settings_server.h"
#include "servers/settings/texture_streaming_settings.h"
#include "servers/settings/texture_streaming_settings_server.h"
#include "servers/settings/tts_persona_settings.h"
#include "servers/settings/tts_persona_settings_server.h"
#include "servers/settings/window_settings.h"
#include "servers/settings/window_settings_server.h"
#include "servers/settings/xr_settings.h"
#include "servers/settings/xr_settings_server.h"
#include "servers/subtitle/dialogue_speaker.h"
#include "servers/subtitle/subtitle.h"
#include "servers/subtitle/subtitle_playback.h"
#include "servers/subtitle/subtitle_resource_format.h"
#include "servers/subtitle/subtitle_server.h"
#include "servers/text/text_server.h"
#include "servers/text/text_server_dummy.h"
#include "servers/text/text_server_extension.h"
#include "servers/tts/tts_server.h"
#include "servers/user_values/user_values.h"
#include "servers/user_values/user_values_server.h"

#ifndef DISABLE_DEPRECATED
#include "servers/audio/effects/audio_effect_limiter.h"
#endif

// 2D physics and navigation.
#ifndef NAVIGATION_2D_DISABLED
#include "servers/navigation_2d/navigation_path_query_parameters_2d.h"
#include "servers/navigation_2d/navigation_path_query_result_2d.h"
#include "servers/navigation_2d/navigation_server_2d.h"
#include "servers/navigation_2d/navigation_server_2d_manager.h"
#endif // NAVIGATION_2D_DISABLED
#ifndef PHYSICS_2D_DISABLED
#include "servers/physics_2d/physics_server_2d.h"
#include "servers/physics_2d/physics_server_2d_dummy.h"
#include "servers/physics_2d/physics_server_2d_extension.h"
#include "servers/physics_2d/physics_server_2d_manager.h"
#endif // PHYSICS_2D_DISABLED

// 3D physics and navigation.
#ifndef NAVIGATION_3D_DISABLED
#include "servers/navigation_3d/navigation_path_query_parameters_3d.h"
#include "servers/navigation_3d/navigation_path_query_result_3d.h"
#include "servers/navigation_3d/navigation_server_3d.h"
#include "servers/navigation_3d/navigation_server_3d_manager.h"
#endif // NAVIGATION_3D_DISABLED
#ifndef PHYSICS_3D_DISABLED
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/physics_3d/physics_server_3d_dummy.h"
#include "servers/physics_3d/physics_server_3d_extension.h"
#include "servers/physics_3d/physics_server_3d_manager.h"
#endif // PHYSICS_3D_DISABLED

// XR
#ifndef XR_DISABLED
#include "servers/xr/xr_body_tracker.h"
#include "servers/xr/xr_controller_tracker.h"
#include "servers/xr/xr_face_tracker.h"
#include "servers/xr/xr_hand_tracker.h"
#include "servers/xr/xr_interface.h"
#include "servers/xr/xr_interface_extension.h"
#include "servers/xr/xr_positional_tracker.h"
#include "servers/xr/xr_server.h"
#include "servers/xr/xr_vrs.h"
#endif // XR_DISABLED

ShaderTypes *shader_types = nullptr;

#ifndef PHYSICS_2D_DISABLED
static PhysicsServer2D *_create_dummy_physics_server_2d() {
	return memnew(PhysicsServer2DDummy);
}
#endif // PHYSICS_2D_DISABLED

#ifndef PHYSICS_3D_DISABLED
static PhysicsServer3D *_create_dummy_physics_server_3d() {
	return memnew(PhysicsServer3DDummy);
}
#endif // PHYSICS_3D_DISABLED

static bool has_server_feature_callback(const String &p_feature) {
	if (RenderingServer::get_singleton()) {
		if (RenderingServer::get_singleton()->has_os_feature(p_feature)) {
			return true;
		}
	}

	return false;
}

static MovieWriterGIF *writer_gif = nullptr;
static MovieWriterPNGWAV *writer_pngwav = nullptr;
static TTSServer *tts_server = nullptr;
static DeviceNotificationServer *device_notification_server = nullptr;
static SubtitleServer *subtitle_server = nullptr;
static UserValuesServer *user_values_server = nullptr;
static ColorTokenServer *color_token_server = nullptr;
static Ref<ResourceFormatLoaderSubtitle> resource_loader_subtitle;
static Ref<ResourceFormatSaverSubtitle> resource_saver_subtitle;
static SettingsServerManager *settings_server_manager = nullptr;
static AudioDeviceSettingsServer *audio_device_settings_server = nullptr;
static AudioBusSettingsServer *audio_bus_settings_server = nullptr;
static LanguageSettingsServer *language_settings_server = nullptr;
static InputSettingsServer *input_settings_server = nullptr;
static InputMapSettingsServer *input_map_settings_server = nullptr;
static WindowSettingsServer *window_settings_server = nullptr;
static EngineSettingsServer *engine_settings_server = nullptr;
static RenderQualitySettingsServer *render_quality_settings_server = nullptr;
static ShadowSettingsServer *shadow_settings_server = nullptr;
static TextureSettingsServer *texture_settings_server = nullptr;
static RenderEffectSettingsServer *render_effect_settings_server = nullptr;
static GraphicsPresetSettingsServer *graphics_preset_settings_server = nullptr;
static AccessibilitySettingsServer *accessibility_settings_server = nullptr;
static TTSPersonaSettingsServer *tts_persona_settings_server = nullptr;
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
static TextureStreamingSettingsServer *texture_streaming_settings_server = nullptr;
#endif
#ifndef _3D_DISABLED
static Camera3DSettingsServer *camera_3d_settings_server = nullptr;
#endif
#if defined(MODULE_OPENXR_ENABLED) && !defined(XR_DISABLED)
static XRSettingsServer *xr_settings_server = nullptr;
#endif

void register_server_types() {
	OS::get_singleton()->benchmark_begin_measure("Servers", "Register Extensions");

	shader_types = memnew(ShaderTypes);

	GDREGISTER_CLASS(TextServerManager);
	GDREGISTER_ABSTRACT_CLASS(TextServer);
	GDREGISTER_CLASS(TextServerExtension);
	GDREGISTER_CLASS(TextServerDummy);

	GDREGISTER_NATIVE_STRUCT(Glyph, "int start = -1;int end = -1;uint8_t count = 0;uint8_t repeat = 1;uint16_t flags = 0;float x_off = 0.f;float y_off = 0.f;float advance = 0.f;RID font_rid;int font_size = 0;int32_t index = 0;int span_index = -1");
	GDREGISTER_NATIVE_STRUCT(CaretInfo, "Rect2 leading_caret;Rect2 trailing_caret;TextServer::Direction leading_direction;TextServer::Direction trailing_direction");

	Engine::get_singleton()->add_singleton(Engine::Singleton("TextServerManager", TextServerManager::get_singleton(), "TextServerManager"));

	GDREGISTER_CLASS(TTSPersona);
	GDREGISTER_ABSTRACT_CLASS(TTSServer);
	tts_server = memnew(TTSServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("TTSServer", TTSServer::get_singleton(), "TTSServer"));
	GDREGISTER_ABSTRACT_CLASS(DeviceNotificationServer);
	device_notification_server = memnew(DeviceNotificationServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("DeviceNotificationServer", DeviceNotificationServer::get_singleton(), "DeviceNotificationServer"));

	GDREGISTER_CLASS(SubtitleSegment);
	GDREGISTER_CLASS(SubtitleValidation);
	GDREGISTER_CLASS(Subtitle);
	GDREGISTER_CLASS(SubtitlePlayback);
	GDREGISTER_CLASS(DialogueSpeaker);
	GDREGISTER_CLASS(DialogueSpeakers);
	GDREGISTER_ABSTRACT_CLASS(SubtitleServer);
	subtitle_server = memnew(SubtitleServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("SubtitleServer", SubtitleServer::get_singleton(), "SubtitleServer"));
	resource_loader_subtitle.instantiate();
	ResourceLoader::add_resource_format_loader(resource_loader_subtitle);
	resource_saver_subtitle.instantiate();
	ResourceSaver::add_resource_format_saver(resource_saver_subtitle);
	ResourceOwnFormats::add_class("Subtitle");

	// Truely (#759): small values a game keeps between runs.
	GDREGISTER_CLASS(UserValues);
	GDREGISTER_ABSTRACT_CLASS(UserValuesServer);
	user_values_server = memnew(UserValuesServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("UserValuesServer", UserValuesServer::get_singleton(), "UserValuesServer"));

	// Truely (#938): colors by name for light, dark and high contrast.
	GDREGISTER_CLASS(ColorTokens);
	GDREGISTER_ABSTRACT_CLASS(ColorTokenServer);
	color_token_server = memnew(ColorTokenServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("ColorTokenServer", ColorTokenServer::get_singleton(), "ColorTokenServer"));

	GDREGISTER_VIRTUAL_CLASS(SettingsServer);
	GDREGISTER_VIRTUAL_CLASS(RecordSettingsServer);
	GDREGISTER_ABSTRACT_CLASS(SettingsServerManager);
	settings_server_manager = memnew(SettingsServerManager);
	Engine::get_singleton()->add_singleton(Engine::Singleton("SettingsServerManager", SettingsServerManager::get_singleton(), "SettingsServerManager"));

	GDREGISTER_CLASS(AudioDeviceSettings);
	GDREGISTER_CLASS(AudioBusSetting);
	GDREGISTER_CLASS(AudioBusSettings);
	GDREGISTER_ABSTRACT_CLASS(AudioDeviceSettingsServer);
	GDREGISTER_ABSTRACT_CLASS(AudioBusSettingsServer);
	audio_device_settings_server = memnew(AudioDeviceSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("AudioDeviceSettingsServer", AudioDeviceSettingsServer::get_singleton(), "AudioDeviceSettingsServer"));
	settings_server_manager->register_server(audio_device_settings_server);
	audio_bus_settings_server = memnew(AudioBusSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("AudioBusSettingsServer", AudioBusSettingsServer::get_singleton(), "AudioBusSettingsServer"));
	settings_server_manager->register_server(audio_bus_settings_server);
	GDREGISTER_CLASS(LanguageSettings);
	GDREGISTER_ABSTRACT_CLASS(LanguageSettingsServer);
	language_settings_server = memnew(LanguageSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("LanguageSettingsServer", LanguageSettingsServer::get_singleton(), "LanguageSettingsServer"));
	settings_server_manager->register_server(language_settings_server);
	GDREGISTER_CLASS(InputSettings);
	GDREGISTER_ABSTRACT_CLASS(InputSettingsServer);
	input_settings_server = memnew(InputSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("InputSettingsServer", InputSettingsServer::get_singleton(), "InputSettingsServer"));
	settings_server_manager->register_server(input_settings_server);
	GDREGISTER_CLASS(InputMapSettingsEvent);
	GDREGISTER_CLASS(InputMapSettingsAction);
	GDREGISTER_CLASS(InputMapSettingsActions);
	GDREGISTER_CLASS(InputMapSettingEvent);
	GDREGISTER_CLASS(InputMapSettingEvents);
	GDREGISTER_CLASS(InputMapSetting);
	GDREGISTER_CLASS(InputMapSettings);
	GDREGISTER_ABSTRACT_CLASS(InputMapSettingsServer);
	GDREGISTER_CLASS(InputActionRebinder);
	input_map_settings_server = memnew(InputMapSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("InputMapSettingsServer", InputMapSettingsServer::get_singleton(), "InputMapSettingsServer"));
	settings_server_manager->register_server(input_map_settings_server);
	GDREGISTER_CLASS(WindowSettings);
	GDREGISTER_ABSTRACT_CLASS(WindowSettingsServer);
	window_settings_server = memnew(WindowSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("WindowSettingsServer", WindowSettingsServer::get_singleton(), "WindowSettingsServer"));
	settings_server_manager->register_server(window_settings_server);
	GDREGISTER_CLASS(EngineSettings);
	GDREGISTER_ABSTRACT_CLASS(EngineSettingsServer);
	engine_settings_server = memnew(EngineSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("EngineSettingsServer", EngineSettingsServer::get_singleton(), "EngineSettingsServer"));
	settings_server_manager->register_server(engine_settings_server);
	GDREGISTER_CLASS(RenderQualitySettings);
	GDREGISTER_ABSTRACT_CLASS(RenderQualitySettingsServer);
	render_quality_settings_server = memnew(RenderQualitySettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("RenderQualitySettingsServer", RenderQualitySettingsServer::get_singleton(), "RenderQualitySettingsServer"));
	settings_server_manager->register_server(render_quality_settings_server);
	GDREGISTER_CLASS(ShadowSettings);
	GDREGISTER_ABSTRACT_CLASS(ShadowSettingsServer);
	shadow_settings_server = memnew(ShadowSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("ShadowSettingsServer", ShadowSettingsServer::get_singleton(), "ShadowSettingsServer"));
	settings_server_manager->register_server(shadow_settings_server);
	GDREGISTER_CLASS(TextureSettings);
	GDREGISTER_ABSTRACT_CLASS(TextureSettingsServer);
	texture_settings_server = memnew(TextureSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("TextureSettingsServer", TextureSettingsServer::get_singleton(), "TextureSettingsServer"));
	settings_server_manager->register_server(texture_settings_server);
	GDREGISTER_CLASS(RenderEffectSettings);
	GDREGISTER_ABSTRACT_CLASS(RenderEffectSettingsServer);
	render_effect_settings_server = memnew(RenderEffectSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("RenderEffectSettingsServer", RenderEffectSettingsServer::get_singleton(), "RenderEffectSettingsServer"));
	settings_server_manager->register_server(render_effect_settings_server);
	// After the four video domains it applies presets to (#25).
	GDREGISTER_CLASS(GraphicsPreset);
	GDREGISTER_CLASS(GraphicsPresetSettings);
	GDREGISTER_ABSTRACT_CLASS(GraphicsPresetSettingsServer);
	graphics_preset_settings_server = memnew(GraphicsPresetSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("GraphicsPresetSettingsServer", GraphicsPresetSettingsServer::get_singleton(), "GraphicsPresetSettingsServer"));
	settings_server_manager->register_server(graphics_preset_settings_server);
	GDREGISTER_CLASS(AccessibilitySettings);
	GDREGISTER_CLASS(AccessibilityColorScheme);
	GDREGISTER_ABSTRACT_CLASS(AccessibilitySettingsServer);
	accessibility_settings_server = memnew(AccessibilitySettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("AccessibilitySettingsServer", AccessibilitySettingsServer::get_singleton(), "AccessibilitySettingsServer"));
	settings_server_manager->register_server(accessibility_settings_server);
	GDREGISTER_CLASS(TTSPersonaSetting);
	GDREGISTER_CLASS(TTSPersonaSettings);
	GDREGISTER_ABSTRACT_CLASS(TTSPersonaSettingsServer);
	tts_persona_settings_server = memnew(TTSPersonaSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("TTSPersonaSettingsServer", TTSPersonaSettingsServer::get_singleton(), "TTSPersonaSettingsServer"));
	settings_server_manager->register_server(tts_persona_settings_server);
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
	// Only with the texture_streaming module (#22); otherwise the domain is missing.
	GDREGISTER_CLASS(TextureStreamingSettings);
	GDREGISTER_ABSTRACT_CLASS(TextureStreamingSettingsServer);
	texture_streaming_settings_server = memnew(TextureStreamingSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("TextureStreamingSettingsServer", TextureStreamingSettingsServer::get_singleton(), "TextureStreamingSettingsServer"));
	settings_server_manager->register_server(texture_streaming_settings_server);
#endif
#ifndef _3D_DISABLED
	// Not with disable_3d (#28): Camera3D is missing.
	GDREGISTER_CLASS(Camera3DSettings);
	GDREGISTER_ABSTRACT_CLASS(Camera3DSettingsServer);
	camera_3d_settings_server = memnew(Camera3DSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("Camera3DSettingsServer", Camera3DSettingsServer::get_singleton(), "Camera3DSettingsServer"));
	settings_server_manager->register_server(camera_3d_settings_server);
#endif
#if defined(MODULE_OPENXR_ENABLED) && !defined(XR_DISABLED)
	// Only with the openxr module (#30); otherwise the domain is missing.
	GDREGISTER_CLASS(XRSettings);
	GDREGISTER_ABSTRACT_CLASS(XRSettingsServer);
	xr_settings_server = memnew(XRSettingsServer);
	Engine::get_singleton()->add_singleton(Engine::Singleton("XRSettingsServer", XRSettingsServer::get_singleton(), "XRSettingsServer"));
	settings_server_manager->register_server(xr_settings_server);
#endif

	OS::get_singleton()->set_has_server_feature_callback(has_server_feature_callback);

	GDREGISTER_ABSTRACT_CLASS(AccessibilityServer);
	GDREGISTER_ABSTRACT_CLASS(DisplayServer);
	GDREGISTER_ABSTRACT_CLASS(RenderingServer);

	GDREGISTER_CLASS(AudioServer);
	GDREGISTER_NATIVE_STRUCT(AudioFrame, "float left;float right");

	GDREGISTER_CLASS(NativeMenu);

	GDREGISTER_CLASS(CameraServer);

	GDREGISTER_CLASS(AudioSample);
	GDREGISTER_CLASS(AudioSamplePlayback);
	GDREGISTER_VIRTUAL_CLASS(AudioEffect);
	GDREGISTER_VIRTUAL_CLASS(AudioEffectInstance);
	GDREGISTER_CLASS(AudioEffectEQ);
	GDREGISTER_CLASS(AudioEffectFilter);
	GDREGISTER_CLASS(AudioBusLayout);

	{
		//audio effects
		GDREGISTER_CLASS(AudioEffectAmplify);

		GDREGISTER_CLASS(AudioEffectReverb);

		GDREGISTER_CLASS(AudioEffectLowPassFilter);
		GDREGISTER_CLASS(AudioEffectHighPassFilter);
		GDREGISTER_CLASS(AudioEffectBandPassFilter);
		GDREGISTER_CLASS(AudioEffectNotchFilter);
		GDREGISTER_CLASS(AudioEffectBandLimitFilter);
		GDREGISTER_CLASS(AudioEffectLowShelfFilter);
		GDREGISTER_CLASS(AudioEffectHighShelfFilter);

		GDREGISTER_CLASS(AudioEffectEQ6);
		GDREGISTER_CLASS(AudioEffectEQ10);
		GDREGISTER_CLASS(AudioEffectEQ21);

		GDREGISTER_CLASS(AudioEffectDistortion);

		GDREGISTER_CLASS(AudioEffectStereoEnhance);

		GDREGISTER_CLASS(AudioEffectPanner);
		GDREGISTER_CLASS(AudioEffectChorus);
		GDREGISTER_CLASS(AudioEffectDelay);
		GDREGISTER_CLASS(AudioEffectCompressor);
		GDREGISTER_CLASS(AudioEffectHardLimiter);
		GDREGISTER_CLASS(AudioEffectPitchShift);
		GDREGISTER_CLASS(AudioEffectPhaser);
		GDREGISTER_CLASS(AudioEffectRecord);
		GDREGISTER_CLASS(AudioEffectSpectrumAnalyzer);
		GDREGISTER_ABSTRACT_CLASS(AudioEffectSpectrumAnalyzerInstance);

		GDREGISTER_CLASS(AudioEffectCapture);

#ifndef DISABLE_DEPRECATED
		GDREGISTER_CLASS(AudioEffectLimiter);
#endif
	}

	GDREGISTER_ABSTRACT_CLASS(RenderData);
	GDREGISTER_CLASS(RenderDataExtension);
	GDREGISTER_ABSTRACT_CLASS(RenderSceneData);
	GDREGISTER_CLASS(RenderSceneDataExtension);

	GDREGISTER_CLASS(RenderSceneBuffersConfiguration);
	GDREGISTER_ABSTRACT_CLASS(RenderSceneBuffers);
	GDREGISTER_CLASS(RenderSceneBuffersExtension);

	GDREGISTER_CLASS(ShaderIncludeDB);

#ifdef RD_ENABLED
	GDREGISTER_ABSTRACT_CLASS(RenderingDevice);
	GDREGISTER_CLASS(RDTextureFormat);
	GDREGISTER_CLASS(RDTextureView);
	GDREGISTER_CLASS(RDAttachmentFormat);
	GDREGISTER_CLASS(RDFramebufferPass);
	GDREGISTER_CLASS(RDSamplerState);
	GDREGISTER_CLASS(RDVertexAttribute);
	GDREGISTER_CLASS(RDUniform);
	GDREGISTER_CLASS(RDPipelineRasterizationState);
	GDREGISTER_CLASS(RDPipelineMultisampleState);
	GDREGISTER_CLASS(RDPipelineDepthStencilState);
	GDREGISTER_CLASS(RDPipelineColorBlendStateAttachment);
	GDREGISTER_CLASS(RDPipelineColorBlendState);
	GDREGISTER_CLASS(RDShaderSource);
	GDREGISTER_CLASS(RDShaderSPIRV);
	GDREGISTER_CLASS(RDShaderFile);
	GDREGISTER_CLASS(RDPipelineSpecializationConstant);
	GDREGISTER_CLASS(RDAccelerationStructureGeometry);
	GDREGISTER_CLASS(RDAccelerationStructureInstance);
	GDREGISTER_CLASS(RDPipelineShader);
	GDREGISTER_CLASS(RDHitGroup);

	GDREGISTER_CLASS(RenderDataRD);
	GDREGISTER_CLASS(RenderSceneDataRD);

	GDREGISTER_CLASS(RenderSceneBuffersRD);
	GDREGISTER_CLASS(FramebufferCacheRD);
	GDREGISTER_CLASS(UniformSetCacheRD);
#endif // RD_ENABLED

	GDREGISTER_CLASS(CameraFeed);

	GDREGISTER_VIRTUAL_CLASS(MovieWriter);

	ServersDebugger::initialize();

#ifndef NAVIGATION_2D_DISABLED
	GDREGISTER_CLASS(NavigationServer2DManager);
	Engine::get_singleton()->add_singleton(Engine::Singleton("NavigationServer2DManager", NavigationServer2DManager::get_singleton(), "NavigationServer2DManager"));

	GDREGISTER_ABSTRACT_CLASS(NavigationServer2D);
	GDREGISTER_CLASS(NavigationPathQueryParameters2D);
	GDREGISTER_CLASS(NavigationPathQueryResult2D);

	GLOBAL_DEF(PropertyInfo(Variant::STRING, NavigationServer2DManager::setting_property_name, PROPERTY_HINT_ENUM, "DEFAULT"), "DEFAULT");

	NavigationServer2DManager::get_singleton()->register_server("Dummy", callable_mp_static(NavigationServer2DManager::create_dummy_server_callback));
#endif // NAVIGATION_2D_DISABLED

#ifndef PHYSICS_2D_DISABLED
	// Physics 2D
	GDREGISTER_CLASS(PhysicsServer2DManager);
	Engine::get_singleton()->add_singleton(Engine::Singleton("PhysicsServer2DManager", PhysicsServer2DManager::get_singleton(), "PhysicsServer2DManager"));

	GDREGISTER_ABSTRACT_CLASS(PhysicsServer2D);
	GDREGISTER_VIRTUAL_CLASS(PhysicsServer2DExtension);
	GDREGISTER_ABSTRACT_CLASS(PhysicsDirectBodyState2D);
	GDREGISTER_VIRTUAL_CLASS(PhysicsDirectBodyState2DExtension);
	GDREGISTER_ABSTRACT_CLASS(PhysicsDirectSpaceState2D);
	GDREGISTER_VIRTUAL_CLASS(PhysicsDirectSpaceState2DExtension);

	GDREGISTER_NATIVE_STRUCT(PhysicsServer2DExtensionRayResult, "Vector2 position;Vector2 normal;RID rid;ObjectID collider_id;Object *collider;int shape");
	GDREGISTER_NATIVE_STRUCT(PhysicsServer2DExtensionShapeResult, "RID rid;ObjectID collider_id;Object *collider;int shape");
	GDREGISTER_NATIVE_STRUCT(PhysicsServer2DExtensionShapeRestInfo, "Vector2 point;Vector2 normal;RID rid;ObjectID collider_id;int shape;Vector2 linear_velocity");
	GDREGISTER_NATIVE_STRUCT(PhysicsServer2DExtensionMotionResult, "Vector2 travel;Vector2 remainder;Vector2 collision_point;Vector2 collision_normal;Vector2 collider_velocity;real_t collision_depth;real_t collision_safe_fraction;real_t collision_unsafe_fraction;int collision_local_shape;ObjectID collider_id;RID collider;int collider_shape");

	GDREGISTER_CLASS(PhysicsRayQueryParameters2D);
	GDREGISTER_CLASS(PhysicsIntersectRayResult2D);
	GDREGISTER_CLASS(PhysicsIntersectRaysResult2D);
	GDREGISTER_CLASS(PhysicsPointQueryParameters2D);
	GDREGISTER_CLASS(PhysicsIntersectPointResult2D);
	GDREGISTER_CLASS(PhysicsShapeQueryParameters2D);
	GDREGISTER_CLASS(PhysicsIntersectShapeResult2D);
	GDREGISTER_CLASS(PhysicsCastMotionResult2D);
	GDREGISTER_CLASS(PhysicsCollideShapeResult2D);
	GDREGISTER_CLASS(PhysicsGetRestInfoResult2D);
	GDREGISTER_CLASS(PhysicsTestMotionParameters2D);
	GDREGISTER_CLASS(PhysicsTestMotionResult2D);

	GLOBAL_DEF(PropertyInfo(Variant::STRING, PhysicsServer2DManager::setting_property_name, PROPERTY_HINT_ENUM, "DEFAULT"), "DEFAULT");

	PhysicsServer2DManager::get_singleton()->register_server("Dummy", callable_mp_static(_create_dummy_physics_server_2d));
#endif // PHYSICS_2D_DISABLED

#ifndef NAVIGATION_3D_DISABLED
	GDREGISTER_CLASS(NavigationServer3DManager);
	Engine::get_singleton()->add_singleton(Engine::Singleton("NavigationServer3DManager", NavigationServer3DManager::get_singleton(), "NavigationServer3DManager"));

	GDREGISTER_ABSTRACT_CLASS(NavigationServer3D);
	GDREGISTER_CLASS(NavigationPathQueryParameters3D);
	GDREGISTER_CLASS(NavigationPathQueryResult3D);

	GLOBAL_DEF(PropertyInfo(Variant::STRING, NavigationServer3DManager::setting_property_name, PROPERTY_HINT_ENUM, "DEFAULT"), "DEFAULT");

	NavigationServer3DManager::get_singleton()->register_server("Dummy", callable_mp_static(NavigationServer3DManager::create_dummy_server_callback));
#endif // NAVIGATION_3D_DISABLED

#ifndef PHYSICS_3D_DISABLED
	// Physics 3D
	GDREGISTER_CLASS(PhysicsServer3DManager);
	Engine::get_singleton()->add_singleton(Engine::Singleton("PhysicsServer3DManager", PhysicsServer3DManager::get_singleton(), "PhysicsServer3DManager"));

	GDREGISTER_ABSTRACT_CLASS(PhysicsServer3D);
	GDREGISTER_VIRTUAL_CLASS(PhysicsServer3DExtension);
	GDREGISTER_ABSTRACT_CLASS(PhysicsDirectBodyState3D);
	GDREGISTER_VIRTUAL_CLASS(PhysicsDirectBodyState3DExtension);
	GDREGISTER_ABSTRACT_CLASS(PhysicsDirectSpaceState3D);
	GDREGISTER_VIRTUAL_CLASS(PhysicsDirectSpaceState3DExtension)
	GDREGISTER_VIRTUAL_CLASS(PhysicsServer3DRenderingServerHandler)

	GDREGISTER_NATIVE_STRUCT(PhysicsServer3DExtensionRayResult, "Vector3 position;Vector3 normal;RID rid;ObjectID collider_id;Object *collider;int shape;int face_index");
	GDREGISTER_NATIVE_STRUCT(PhysicsServer3DExtensionShapeResult, "RID rid;ObjectID collider_id;Object *collider;int shape");
	GDREGISTER_NATIVE_STRUCT(PhysicsServer3DExtensionShapeRestInfo, "Vector3 point;Vector3 normal;RID rid;ObjectID collider_id;int shape;Vector3 linear_velocity");
	GDREGISTER_NATIVE_STRUCT(PhysicsServer3DExtensionMotionCollision, "Vector3 position;Vector3 normal;Vector3 collider_velocity;Vector3 collider_angular_velocity;real_t depth;int local_shape;ObjectID collider_id;RID collider;int collider_shape");
	GDREGISTER_NATIVE_STRUCT(PhysicsServer3DExtensionMotionResult, "Vector3 travel;Vector3 remainder;real_t collision_depth;real_t collision_safe_fraction;real_t collision_unsafe_fraction;PhysicsServer3DExtensionMotionCollision collisions[32];int collision_count");

	GDREGISTER_CLASS(PhysicsRayQueryParameters3D);
	GDREGISTER_CLASS(PhysicsIntersectRayResult3D);
	GDREGISTER_CLASS(PhysicsIntersectRaysResult3D);
	GDREGISTER_CLASS(PhysicsPointQueryParameters3D);
	GDREGISTER_CLASS(PhysicsIntersectPointResult3D);
	GDREGISTER_CLASS(PhysicsShapeQueryParameters3D);
	GDREGISTER_CLASS(PhysicsIntersectShapeResult3D);
	GDREGISTER_CLASS(PhysicsCastMotionResult3D);
	GDREGISTER_CLASS(PhysicsCollideShapeResult3D);
	GDREGISTER_CLASS(PhysicsGetRestInfoResult3D);
	GDREGISTER_CLASS(PhysicsTestMotionParameters3D);
	GDREGISTER_CLASS(PhysicsTestMotionResult3D);

	GLOBAL_DEF(PropertyInfo(Variant::STRING, PhysicsServer3DManager::setting_property_name, PROPERTY_HINT_ENUM, "DEFAULT"), "DEFAULT");

	PhysicsServer3DManager::get_singleton()->register_server("Dummy", callable_mp_static(_create_dummy_physics_server_3d));
#endif // PHYSICS_3D_DISABLED

#ifndef XR_DISABLED
	GDREGISTER_ABSTRACT_CLASS(XRInterface);
	GDREGISTER_ABSTRACT_CLASS(XRTracker);
	GDREGISTER_CLASS(XRVRS);
	GDREGISTER_CLASS(XRPositionalTracker);
	GDREGISTER_CLASS(XRBodyTracker);
	GDREGISTER_CLASS(XRControllerTracker);
	GDREGISTER_CLASS(XRFaceTracker);
	GDREGISTER_CLASS(XRHandTracker);
	GDREGISTER_CLASS(XRInterfaceExtension); // can't register this as virtual because we need a creation function for our extensions.
	GDREGISTER_CLASS(XRPose);
	GDREGISTER_CLASS(XRServer);
#endif // XR_DISABLED

	if constexpr (GD_IS_CLASS_ENABLED(MovieWriterPNGWAV)) {
		writer_pngwav = memnew(MovieWriterPNGWAV);
		MovieWriter::add_writer(writer_pngwav);
	}
	if constexpr (GD_IS_CLASS_ENABLED(MovieWriterGIF)) {
		writer_gif = memnew(MovieWriterGIF);
		MovieWriter::add_writer(writer_gif);
	}
	ClipWriter::add_format(ClipWriter::FORMAT_GIF, ClipWriterGIF::create_gif);

	OS::get_singleton()->benchmark_end_measure("Servers", "Register Extensions");
}

void unregister_server_types() {
	OS::get_singleton()->benchmark_begin_measure("Servers", "Unregister Extensions");

	ServersDebugger::deinitialize();
	memdelete(shader_types);
	ResourceLoader::remove_resource_format_loader(resource_loader_subtitle);
	resource_loader_subtitle.unref();
	ResourceOwnFormats::remove_class("Subtitle");
	ResourceSaver::remove_resource_format_saver(resource_saver_subtitle);
	resource_saver_subtitle.unref();
	memdelete(subtitle_server);
	subtitle_server = nullptr;
	memdelete(color_token_server);
	color_token_server = nullptr;
	memdelete(user_values_server);
	user_values_server = nullptr;
	memdelete(device_notification_server);
	device_notification_server = nullptr;
	memdelete(tts_server);
	tts_server = nullptr;
	// Settings domains unregister from the manager in their destructor, so they go first.
#if defined(MODULE_OPENXR_ENABLED) && !defined(XR_DISABLED)
	memdelete(xr_settings_server);
	xr_settings_server = nullptr;
#endif
#ifndef _3D_DISABLED
	memdelete(camera_3d_settings_server);
	camera_3d_settings_server = nullptr;
#endif
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
	memdelete(texture_streaming_settings_server);
	texture_streaming_settings_server = nullptr;
#endif
	memdelete(graphics_preset_settings_server);
	graphics_preset_settings_server = nullptr;
	memdelete(render_effect_settings_server);
	render_effect_settings_server = nullptr;
	memdelete(tts_persona_settings_server);
	tts_persona_settings_server = nullptr;
	memdelete(accessibility_settings_server);
	accessibility_settings_server = nullptr;
	memdelete(texture_settings_server);
	texture_settings_server = nullptr;
	memdelete(shadow_settings_server);
	shadow_settings_server = nullptr;
	memdelete(render_quality_settings_server);
	render_quality_settings_server = nullptr;
	memdelete(engine_settings_server);
	engine_settings_server = nullptr;
	memdelete(window_settings_server);
	window_settings_server = nullptr;
	memdelete(input_map_settings_server);
	input_map_settings_server = nullptr;
	memdelete(input_settings_server);
	input_settings_server = nullptr;
	memdelete(language_settings_server);
	language_settings_server = nullptr;
	memdelete(audio_bus_settings_server);
	audio_bus_settings_server = nullptr;
	memdelete(audio_device_settings_server);
	audio_device_settings_server = nullptr;
	memdelete(settings_server_manager);
	settings_server_manager = nullptr;
	if constexpr (GD_IS_CLASS_ENABLED(MovieWriterPNGWAV)) {
		memdelete(writer_pngwav);
	}
	if constexpr (GD_IS_CLASS_ENABLED(MovieWriterGIF)) {
		memdelete(writer_gif);
	}

	OS::get_singleton()->benchmark_end_measure("Servers", "Unregister Extensions");
}

void register_server_singletons() {
	OS::get_singleton()->benchmark_begin_measure("Servers", "Register Singletons");

	Engine::get_singleton()->add_singleton(Engine::Singleton("AccessibilityServer", AccessibilityServer::get_singleton(), "AccessibilityServer"));
	Engine::get_singleton()->add_singleton(Engine::Singleton("AudioServer", AudioServer::get_singleton(), "AudioServer"));
	Engine::get_singleton()->add_singleton(Engine::Singleton("CameraServer", CameraServer::get_singleton(), "CameraServer"));
	Engine::get_singleton()->add_singleton(Engine::Singleton("DisplayServer", DisplayServer::get_singleton(), "DisplayServer"));
	Engine::get_singleton()->add_singleton(Engine::Singleton("NativeMenu", NativeMenu::get_singleton(), "NativeMenu"));
	Engine::get_singleton()->add_singleton(Engine::Singleton("RenderingServer", RenderingServer::get_singleton(), "RenderingServer"));
#ifndef NAVIGATION_2D_DISABLED
	Engine::get_singleton()->add_singleton(Engine::Singleton("NavigationServer2D", NavigationServer2D::get_singleton(), "NavigationServer2D"));
#endif // NAVIGATION_2D_DISABLED
#ifndef NAVIGATION_3D_DISABLED
	Engine::get_singleton()->add_singleton(Engine::Singleton("NavigationServer3D", NavigationServer3D::get_singleton(), "NavigationServer3D"));
#endif // NAVIGATION_3D_DISABLED
#ifndef PHYSICS_2D_DISABLED
	Engine::get_singleton()->add_singleton(Engine::Singleton("PhysicsServer2D", PhysicsServer2D::get_singleton(), "PhysicsServer2D"));
#endif // PHYSICS_2D_DISABLED
#ifndef PHYSICS_3D_DISABLED
	Engine::get_singleton()->add_singleton(Engine::Singleton("PhysicsServer3D", PhysicsServer3D::get_singleton(), "PhysicsServer3D"));
#endif // PHYSICS_3D_DISABLED
#ifndef XR_DISABLED
	Engine::get_singleton()->add_singleton(Engine::Singleton("XRServer", XRServer::get_singleton(), "XRServer"));
#endif // XR_DISABLED

	OS::get_singleton()->benchmark_end_measure("Servers", "Register Singletons");
}
