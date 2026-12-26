/**************************************************************************/
/*  register_editor_types.cpp                                             */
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

#include "register_editor_types.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "editor/animation/animation_tree_editor_plugin.h"
#include "editor/audio/audio_stream_randomizer_editor_plugin.h"
#include "editor/audio/subtitles_dock.h"
#include "editor/data/cfg_editor_format.h"
#include "editor/data/data_deserialize_from_dialog.h"
#include "editor/data/data_serialize_as_dialog.h"
#include "editor/data/data_serialize_layout_dialog.h"
#include "editor/data/data_serialize_menu_plugin.h"
#include "editor/data/data_serialize_settings_popup.h"
#include "editor/data/data_table_editor_format.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/data/file_data_tree_dock.h"
#include "editor/data/localization_catalog_editor_plugin.h"
#include "editor/debugger/debug_adapter/debug_adapter_server.h"
#include "editor/debugger/editor_debugger_plugin.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/export/editor_export_platform.h"
#include "editor/export/editor_export_platform_apple_embedded.h"
#include "editor/export/editor_export_platform_extension.h"
#include "editor/export/editor_export_platform_pc.h"
#include "editor/export/editor_export_plugin.h"
#include "editor/export/pck_export_plugin.h"
#include "editor/export/pck_package_dock.h"
#include "editor/export/pck_package_exporter.h"
#include "editor/export/register_exporters.h"
#include "editor/export/streaming_assets_export_plugin.h"
#include "editor/export/streaming_assets_pack_builder.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/file_system/editor_paths.h"
#include "editor/gui/editor_data_table_grid.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_spin_slider.h"
#include "editor/gui/editor_toaster.h"
#include "editor/import/3d/resource_importer_obj.h"
#include "editor/import/3d/resource_importer_scene.h"
#include "editor/import/editor_import_plugin.h"
#include "editor/import/resource_importer_bitmask.h"
#include "editor/import/resource_importer_bmfont.h"
#include "editor/import/resource_importer_csv_dataset.h"
#include "editor/import/resource_importer_csv_translation.h"
#include "editor/import/resource_importer_dynamic_font.h"
#include "editor/import/resource_importer_image.h"
#include "editor/import/resource_importer_imagefont.h"
#include "editor/import/resource_importer_layered_texture.h"
#include "editor/import/resource_importer_shader_file.h"
#include "editor/import/resource_importer_streamed_texture.h"
#include "editor/import/resource_importer_svg.h"
#include "editor/import/resource_importer_texture.h"
#include "editor/import/resource_importer_texture_atlas.h"
#include "editor/import/resource_importer_wav.h"
#include "editor/inspector/audio_bus_settings_editor_plugin.h"
#include "editor/inspector/audio_command_editor_plugin.h"
#include "editor/inspector/audio_device_property.h"
#include "editor/inspector/audio_stream_info_editor_plugin.h"
#include "editor/inspector/audio_stream_transition_editor_plugin.h"
#include "editor/inspector/bitmask_edit_editor_plugin.h"
#include "editor/inspector/clock_inspector_plugin.h"
#include "editor/inspector/color_token_theme_editor_plugin.h"
#include "editor/inspector/data_file_inspector_plugin.h"
#include "editor/inspector/editor_context_menu_plugin.h"
#include "editor/inspector/editor_resource_picker.h"
#include "editor/inspector/editor_resource_preview.h"
#include "editor/inspector/editor_resource_tooltip_plugins.h"
#include "editor/inspector/files_manifest_editor_plugin.h"
#include "editor/inspector/http_request_target_editor_plugin.h"
#include "editor/inspector/input_action_editor_plugin.h"
#include "editor/inspector/input_event_editor_plugin.h"
#include "editor/inspector/pck_package_editor_plugin.h"
#include "editor/inspector/sub_viewport_preview_editor_plugin.h"
#include "editor/inspector/subtitle_editor_plugin.h"
#include "editor/inspector/tool_button_editor_plugin.h"
#include "editor/inspector/video_command_editor_plugin.h"
#include "editor/inspector/video_stream_playlist_editor_plugin.h"
#include "editor/inspector/video_stream_transition_editor_plugin.h"
#include "editor/inspector/video_stream_transitions_editor_plugin.h"
#include "editor/plugins/pck_extract_editor_plugin.h"
#include "editor/plugins/transition_template_editor_plugin.h"
#include "editor/scene/2d/camera_2d_editor_plugin.h"
#include "editor/scene/2d/light_occluder_2d_editor_plugin.h"
#include "editor/scene/2d/line_2d_editor_plugin.h"
#include "editor/scene/2d/particles_2d_editor_plugin.h"
#include "editor/scene/2d/path_2d_editor_plugin.h"
#include "editor/scene/2d/path_graph_2d_editor_plugin.h"
#include "editor/scene/2d/physics/cast_2d_editor_plugin.h"
#include "editor/scene/2d/physics/collision_chunk_2d_editor_plugin.h"
#include "editor/scene/2d/physics/collision_polygon_2d_editor_plugin.h"
#include "editor/scene/2d/physics/collision_shape_2d_editor_plugin.h"
#include "editor/scene/2d/polygon_2d_editor_plugin.h"
#include "editor/scene/2d/scene_paint_2d_editor_plugin.h"
#include "editor/scene/2d/skeleton_2d_editor_plugin.h"
#include "editor/scene/2d/sprite_2d_editor_plugin.h"
#include "editor/scene/2d/sprite_layer_editor_plugin.h"
#include "editor/scene/2d/sprite_set_entry_editor_plugin.h"
#include "editor/scene/3d/bone_map_editor_plugin.h"
#include "editor/scene/3d/camera_3d_editor_plugin.h"
#include "editor/scene/3d/gpu_particles_collision_sdf_editor_plugin.h"
#include "editor/scene/3d/lightmap_gi_editor_plugin.h"
#include "editor/scene/3d/mesh_editor_plugin.h"
#include "editor/scene/3d/mesh_instance_3d_editor_plugin.h"
#include "editor/scene/3d/mesh_library_editor_plugin.h"
#include "editor/scene/3d/multimesh_editor_plugin.h"
#include "editor/scene/3d/node_3d_editor_gizmos.h"
#include "editor/scene/3d/occluder_instance_3d_editor_plugin.h"
#include "editor/scene/3d/particles_3d_editor_plugin.h"
#include "editor/scene/3d/path_3d_editor_plugin.h"
#include "editor/scene/3d/physics/collision_chunk_3d_editor_plugin.h"
#include "editor/scene/3d/physics/physical_bone_3d_editor_plugin.h"
#include "editor/scene/3d/polygon_3d_editor_plugin.h"
#include "editor/scene/3d/skeleton_3d_editor_plugin.h"
#include "editor/scene/3d/voxel_gi_editor_plugin.h"
#include "editor/scene/curve_editor_plugin.h"
#include "editor/scene/gradient_editor_plugin.h"
#include "editor/scene/gui/control_editor_plugin.h"
#include "editor/scene/gui/font_config_plugin.h"
#include "editor/scene/gui/margin_container_editor_plugin.h"
#include "editor/scene/gui/responsive_container_editor_plugin.h"
#include "editor/scene/gui/style_box_editor_plugin.h"
#include "editor/scene/gui/theme_editor_plugin.h"
#include "editor/scene/gui/virtual_joystick_editor_plugin.h"
#include "editor/scene/material_editor_plugin.h"
#include "editor/scene/packed_scene_editor_plugin.h"
#include "editor/scene/resource_preloader_editor_plugin.h"
#include "editor/scene/sprite_frames_editor_plugin.h"
#include "editor/scene/texture/audio_spectrum_texture_editor_plugin.h"
#include "editor/scene/texture/bit_map_editor_plugin.h"
#include "editor/scene/texture/drawable_texture_2d_editor_plugin.h"
#include "editor/scene/texture/gradient_texture_2d_editor_plugin.h"
#include "editor/scene/texture/sprite_sheet_editor_plugin.h"
#include "editor/scene/texture/texture_3d_editor_plugin.h"
#include "editor/scene/texture/texture_editor_plugin.h"
#include "editor/scene/texture/texture_layered_editor_plugin.h"
#include "editor/scene/texture/texture_region_editor_plugin.h"
#include "editor/script/editor_script.h"
#include "editor/script/editor_script_plugin.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/script/syntax_highlighters.h"
#include "editor/settings/cheat_codes_settings_editor.h"
#include "editor/settings/color_tokens_editor.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_feature_profile.h"
#include "editor/settings/editor_settings.h"
#include "editor/settings/localization_settings_editor.h"
#include "editor/settings/preloads_settings_editor.h"
#include "editor/shader/shader_editor_plugin.h"
#include "editor/shader/shader_file_editor_plugin.h"
#include "editor/translations/editor_translation_parser.h"
#include "editor/version_control/editor_vcs_interface.h"
#include "servers/rendering/rendering_server.h"

#ifndef DISABLE_DEPRECATED
#include "editor/scene/2d/parallax_background_editor_plugin.h"
#include "editor/scene/3d/skeleton_ik_3d_editor_plugin.h"
#endif

static EditorDataFormats *_editor_data_formats = nullptr;

void register_editor_types() {
	OS::get_singleton()->benchmark_begin_measure("Editor", "Register Types");

	ResourceLoader::set_timestamp_on_load(true);
	ResourceSaver::set_timestamp_on_save(true);

	EditorStringNames::create();

	GDREGISTER_CLASS(EditorPaths);
	GDREGISTER_VIRTUAL_CLASS(EditorDataFormat);
	GDREGISTER_ABSTRACT_CLASS(EditorDataFormats);
	GDREGISTER_ABSTRACT_CLASS(ScenePaint2DEditor);
	GDREGISTER_VIRTUAL_CLASS(EditorPlugin);
	GDREGISTER_CLASS(EditorTranslationParserPlugin);
	GDREGISTER_CLASS(EditorImportPlugin);
	GDREGISTER_CLASS(EditorScript);
	GDREGISTER_CLASS(EditorDock);
	GDREGISTER_CLASS(EditorSelection);
	GDREGISTER_CLASS(EditorFileDialog);
	GDREGISTER_VIRTUAL_CLASS(EditorSettings);
	GDREGISTER_ABSTRACT_CLASS(EditorToaster);
	GDREGISTER_ABSTRACT_CLASS(EditorResourcePreview);
	GDREGISTER_CLASS(EditorResourcePreviewGenerator);
	GDREGISTER_CLASS(EditorResourceTooltipPlugin);
	GDREGISTER_ABSTRACT_CLASS(EditorFileSystem);
	GDREGISTER_CLASS(EditorFileSystemDirectory);
	GDREGISTER_CLASS(EditorVCSInterface);
	GDREGISTER_ABSTRACT_CLASS(ScriptEditor);
	GDREGISTER_ABSTRACT_CLASS(ScriptEditorBase);
	GDREGISTER_CLASS(EditorSyntaxHighlighter);
	GDREGISTER_ABSTRACT_CLASS(EditorInterface);
	GDREGISTER_CLASS(EditorExportPlugin);
	GDREGISTER_ABSTRACT_CLASS(EditorExportPlatform);
	GDREGISTER_ABSTRACT_CLASS(EditorExportPlatformPC);
	GDREGISTER_ABSTRACT_CLASS(EditorExportPlatformAppleEmbedded);
	GDREGISTER_CLASS(EditorExportPlatformExtension);
	GDREGISTER_ABSTRACT_CLASS(EditorExportPreset);
	GDREGISTER_ABSTRACT_CLASS(StreamingAssetsExportPlugin);
	GDREGISTER_ABSTRACT_CLASS(StreamingAssetsPackBuilder);
	GDREGISTER_ABSTRACT_CLASS(PCKPackageExporter);

	register_exporter_types();

	GDREGISTER_CLASS(EditorResourceConversionPlugin);
	GDREGISTER_CLASS(EditorInspector);
	GDREGISTER_CLASS(EditorInspectorPlugin);
	GDREGISTER_CLASS(EditorProperty);
	GDREGISTER_CLASS(ScriptCreateDialog);
	GDREGISTER_CLASS(EditorFeatureProfile);
	GDREGISTER_CLASS(EditorSpinSlider);
	GDREGISTER_INTERNAL_CLASS(SubtitlesTableGrid); // Fork: the segment table of the Subtitles dock (#533).
	GDREGISTER_INTERNAL_CLASS(EditorDataTableGrid); // Fork: DataTableGrid with Inspector cell editors (#479).
	GDREGISTER_INTERNAL_CLASS(PCKPackageTableGrid); // Fork: the file table of the PCK Package dock (#465).
	// Fork: connects its own `confirmed` signal in the constructor, which needs the class in ClassDB (#754).
	GDREGISTER_INTERNAL_CLASS(PCKPackageBuildDialog);
	// Fork: the tables of the data files (#480).
	GDREGISTER_INTERNAL_CLASS(FileDataTable);
	GDREGISTER_INTERNAL_CLASS(FirstPaintStep); // Fork: undo of the first step of a painted texture (#940).
	GDREGISTER_INTERNAL_CLASS(ClockDateEditor); // Fork: date fields of the Clock editors (#790).
	GDREGISTER_INTERNAL_CLASS(EditorInspectorPluginAudioStreamInfo); // Fork: track information of imported audio files (#505).
	GDREGISTER_INTERNAL_CLASS(DataSerializeMenuPlugin); // #868
	GDREGISTER_INTERNAL_CLASS(DataSerializeAsDialog);
	GDREGISTER_INTERNAL_CLASS(DataSerializeSettingsPopup);
	GDREGISTER_INTERNAL_CLASS(DataSerializeLayoutDialog);
	GDREGISTER_INTERNAL_CLASS(DataDeserializeFromDialog);
	GDREGISTER_INTERNAL_CLASS(CheatCodesSettingsEditor); // Fork: the Project Settings tab "Cheat Codes" (#647).
	GDREGISTER_INTERNAL_CLASS(LocalizationSettingsEditor); // Fork: the Project Settings tab "Localization" (#756).
	GDREGISTER_INTERNAL_CLASS(ColorTokensEditor); // Fork: the Project Settings tab "Colors" (#938).
	GDREGISTER_INTERNAL_CLASS(PreloadsSettingsEditor); // Fork: the Project Settings tab "Preloads" (#757).
	GDREGISTER_INTERNAL_CLASS(EditorDataDocument); // Fork: one data file with View Mode and Edit Mode (#871).
	GDREGISTER_INTERNAL_CLASS(FileDataTablesDock); // Fork: the Tables dock of data files (#873).
	GDREGISTER_CLASS(EditorResourcePicker);
	GDREGISTER_CLASS(EditorScriptPicker);
	GDREGISTER_ABSTRACT_CLASS(EditorUndoRedoManager);
	GDREGISTER_CLASS(EditorContextMenuPlugin);

	GDREGISTER_ABSTRACT_CLASS(FileSystemDock);
	GDREGISTER_VIRTUAL_CLASS(EditorFileSystemImportFormatSupportQuery);

	GDREGISTER_VIRTUAL_CLASS(EditorCommandPalette);
	GDREGISTER_CLASS(EditorDebuggerPlugin);
	GDREGISTER_ABSTRACT_CLASS(EditorDebuggerSession);

	// 3D editor foundational classes.
	GDREGISTER_CLASS(EditorNode3DGizmo);
	GDREGISTER_CLASS(EditorNode3DGizmoPlugin);
	GDREGISTER_CLASS(EditorSceneFormatImporter);
	GDREGISTER_CLASS(EditorScenePostImportPlugin);
	GDREGISTER_CLASS(EditorScenePostImport);

	// Required to document import options in the class reference.
	GDREGISTER_CLASS(ResourceImporterBitMap);
	GDREGISTER_CLASS(ResourceImporterBMFont);
	GDREGISTER_CLASS(ResourceImporterCSVDataset);
	GDREGISTER_CLASS(ResourceImporterCSVTranslation);
	GDREGISTER_CLASS(ResourceImporterDynamicFont);
	GDREGISTER_CLASS(ResourceImporterImage);
	GDREGISTER_CLASS(ResourceImporterImageFont);
	GDREGISTER_CLASS(ResourceImporterSVG);
	GDREGISTER_CLASS(ResourceImporterLayeredTexture);
	GDREGISTER_CLASS(ResourceImporterOBJ);
	GDREGISTER_CLASS(ResourceImporterScene);
	GDREGISTER_CLASS(ResourceImporterShaderFile);
	GDREGISTER_CLASS(ResourceImporterTexture);
	GDREGISTER_CLASS(ResourceImporterTextureAtlas);
	GDREGISTER_CLASS(ResourceImporterWAV);
	GDREGISTER_CLASS(ResourceImporterStreamedTexture);

	// This list is alphabetized, and plugins that depend on Node2D or Node3D are in their own section below.
	EditorPlugins::add_by_type<AnimationTreeEditorPlugin>();
	EditorPlugins::add_by_type<FileDataTablesDockPlugin>();
	EditorPlugins::add_by_type<FileDataTreeDockPlugin>();
	EditorPlugins::add_by_type<LocalizationCatalogEditorPlugin>();
	EditorPlugins::add_by_type<AudioBusSettingsEditorPlugin>();
	EditorPlugins::add_by_type<AudioCommandEditorPlugin>();
	EditorPlugins::add_by_type<AudioDeviceEditorPlugin>();
	EditorPlugins::add_by_type<ClockEditorPlugin>();
	EditorPlugins::add_by_type<ColorTokenThemeEditorPlugin>();
	EditorPlugins::add_by_type<InputActionEditorPlugin>();
	EditorPlugins::add_by_type<AudioSpectrumTextureEditorPlugin>();
	EditorPlugins::add_by_type<AudioStreamRandomizerEditorPlugin>();
	EditorPlugins::add_by_type<AudioStreamInfoEditorPlugin>();
	EditorPlugins::add_by_type<AudioStreamTransitionEditorPlugin>();
	EditorPlugins::add_by_type<BitMapEditorPlugin>();
	EditorPlugins::add_by_type<BitmaskEditEditorPlugin>();
	EditorPlugins::add_by_type<ControlEditorPlugin>();
	EditorPlugins::add_by_type<CurveEditorPlugin>();
	EditorPlugins::add_by_type<DataFileInspectorEditorPlugin>();
	if (!Engine::get_singleton()->is_recovery_mode_hint()) {
		EditorPlugins::add_by_type<DebugAdapterServer>();
	}
	EditorPlugins::add_by_type<EditorScriptPlugin>();
	EditorPlugins::add_by_type<FilesManifestEditorPlugin>();
	EditorPlugins::add_by_type<FontEditorPlugin>();
	EditorPlugins::add_by_type<GradientEditorPlugin>();
	EditorPlugins::add_by_type<GradientTexture2DEditorPlugin>();
	EditorPlugins::add_by_type<HTTPRequestTargetEditorPlugin>();
	EditorPlugins::add_by_type<InputEventEditorPlugin>();
	EditorPlugins::add_by_type<MarginContainerEditorPlugin>();
	EditorPlugins::add_by_type<MaterialEditorPlugin>();
	EditorPlugins::add_by_type<PackedSceneEditorPlugin>();
	EditorPlugins::add_by_type<PCKExtractEditorPlugin>();
	EditorPlugins::add_by_type<PCKPackageEditorPlugin>();
	EditorPlugins::add_by_type<SubtitleEditorPlugin>();
	EditorPlugins::add_by_type<PCKPackageExporterEditorPlugin>();
	EditorPlugins::add_by_type<ResourcePreloaderEditorPlugin>();
	EditorPlugins::add_by_type<ResponsiveContainerEditorPlugin>();
	EditorPlugins::add_by_type<ShaderEditorPlugin>();
	EditorPlugins::add_by_type<ShaderFileEditorPlugin>();
	EditorPlugins::add_by_type<SpriteFramesEditorPlugin>();
	EditorPlugins::add_by_type<StyleBoxEditorPlugin>();
	EditorPlugins::add_by_type<SubViewportPreviewEditorPlugin>();
	EditorPlugins::add_by_type<Texture3DEditorPlugin>();
	EditorPlugins::add_by_type<TextureEditorPlugin>();
	EditorPlugins::add_by_type<TextureLayeredEditorPlugin>();
	EditorPlugins::add_by_type<TextureRegionEditorPlugin>();
	EditorPlugins::add_by_type<DrawableTexture2DEditorPlugin>(); // Fork: paint window (#940).
	EditorPlugins::add_by_type<SpriteSheetEditorPlugin>();
	EditorPlugins::add_by_type<ThemeEditorPlugin>();
	EditorPlugins::add_by_type<ToolButtonEditorPlugin>();
	EditorPlugins::add_by_type<TransitionTemplateEditorPlugin>();
	EditorPlugins::add_by_type<VideoCommandEditorPlugin>();
	EditorPlugins::add_by_type<VideoStreamPlaylistEditorPlugin>();
	EditorPlugins::add_by_type<VideoStreamTransitionEditorPlugin>();
	EditorPlugins::add_by_type<VideoStreamTransitionsEditorPlugin>();
	EditorPlugins::add_by_type<VirtualJoystickEditorPlugin>();

	// Node2D-based editor plugins.
	EditorPlugins::add_by_type<Camera2DEditorPlugin>();
	EditorPlugins::add_by_type<CPUParticles2DEditorPlugin>();
	EditorPlugins::add_by_type<GPUParticles2DEditorPlugin>();
	EditorPlugins::add_by_type<LightOccluder2DEditorPlugin>();
	EditorPlugins::add_by_type<Line2DEditorPlugin>();
	EditorPlugins::add_by_type<Path2DEditorPlugin>();
	EditorPlugins::add_by_type<PathGraph2DEditorPlugin>();
	EditorPlugins::add_by_type<Polygon2DEditorPlugin>();
	EditorPlugins::add_by_type<Skeleton2DEditorPlugin>();
	EditorPlugins::add_by_type<Sprite2DEditorPlugin>();
	EditorPlugins::add_by_type<SpriteLayerEditorPlugin>();
	EditorPlugins::add_by_type<SpriteSetEntryEditorPlugin>();
	EditorPlugins::add_by_type<ScenePaint2DEditorPlugin>();
	// 2D physics editor plugins.
	EditorPlugins::add_by_type<Cast2DEditorPlugin>();
	EditorPlugins::add_by_type<CollisionChunk2DEditorPlugin>();
	EditorPlugins::add_by_type<CollisionPolygon2DEditorPlugin>();
	EditorPlugins::add_by_type<CollisionShape2DEditorPlugin>();
#ifndef DISABLE_DEPRECATED
	EditorPlugins::add_by_type<ParallaxBackgroundEditorPlugin>();
#endif

	// 3D editor plugins.
	EditorPlugins::add_by_type<BoneMapEditorPlugin>();
	EditorPlugins::add_by_type<Camera3DEditorPlugin>();
	EditorPlugins::add_by_type<CPUParticles3DEditorPlugin>();
	EditorPlugins::add_by_type<GPUParticles3DEditorPlugin>();
	EditorPlugins::add_by_type<GPUParticlesCollisionSDF3DEditorPlugin>();
	EditorPlugins::add_by_type<LightmapGIEditorPlugin>();
	EditorPlugins::add_by_type<MeshEditorPlugin>();
	EditorPlugins::add_by_type<MeshInstance3DEditorPlugin>();
	EditorPlugins::add_by_type<MeshLibraryEditorPlugin>();
	EditorPlugins::add_by_type<OccluderInstance3DEditorPlugin>();
	EditorPlugins::add_by_type<MultiMeshEditorPlugin>();
	EditorPlugins::add_by_type<Path3DEditorPlugin>();
	EditorPlugins::add_by_type<Polygon3DEditorPlugin>();
	EditorPlugins::add_by_type<Skeleton3DEditorPlugin>();
	EditorPlugins::add_by_type<VoxelGIEditorPlugin>();
	// 3D physics editor plugins.
	EditorPlugins::add_by_type<CollisionChunk3DEditorPlugin>();
	EditorPlugins::add_by_type<PhysicalBone3DEditorPlugin>();
#ifndef DISABLE_DEPRECATED
	EditorPlugins::add_by_type<SkeletonIK3DEditorPlugin>();
#endif

	// For correct doc generation.
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "editor/run/main_run_args", PROPERTY_HINT_NONE, "monospace"), "");

	GLOBAL_DEF(PropertyInfo(Variant::STRING, "editor/script/templates_search_path", PROPERTY_HINT_DIR), "res://script_templates");
	// Fork (#757): the Preloads tab edits these two; hidden from the General tab like `autoload/`.
	PreloadsSettingsEditor::hide_settings_from_general();
	// Fork: the largest data file the Tables and Tree docks read (#873).
	GLOBAL_DEF(PropertyInfo(Variant::INT, EditorDataDocument::SETTING_MAX_FILE_SIZE, PROPERTY_HINT_RANGE, "1,1024,1,or_greater,suffix:MiB"), EditorDataDocument::DEFAULT_MAX_FILE_SIZE_MB);

	GLOBAL_DEF("editor/naming/default_signal_callback_name", "_on_{node_name}_{signal_name}");
	GLOBAL_DEF("editor/naming/default_signal_callback_to_self_name", "_on_{signal_name}");
	GLOBAL_DEF(PropertyInfo(Variant::INT, "editor/naming/scene_name_casing", PROPERTY_HINT_ENUM, "Auto,PascalCase,snake_case,kebab-case,camelCase"), EditorNode::SCENE_NAME_CASING_SNAKE_CASE);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "editor/naming/script_name_casing", PROPERTY_HINT_ENUM, "Auto,PascalCase,snake_case,kebab-case,camelCase"), ScriptLanguage::SCRIPT_NAME_CASING_AUTO);

	GLOBAL_DEF("editor/import/reimport_missing_imported_files", true);
	GLOBAL_DEF("editor/import/use_multiple_threads", true);

	GLOBAL_DEF(PropertyInfo(Variant::INT, "editor/import/atlas_max_width", PROPERTY_HINT_RANGE, "128,8192,1,or_greater"), 2048);

	GLOBAL_DEF("editor/export/convert_text_resources_to_binary", true);

	GLOBAL_DEF("editor/version_control/plugin_name", "");
	GLOBAL_DEF("editor/version_control/autoload_on_startup", false);

	EditorInterface::create();
	Engine::Singleton ei_singleton = Engine::Singleton("EditorInterface", EditorInterface::get_singleton());
	ei_singleton.editor_only = true;
	Engine::get_singleton()->add_singleton(ei_singleton);

	_editor_data_formats = memnew(EditorDataFormats);
	Engine::Singleton formats_singleton = Engine::Singleton("EditorDataFormats", _editor_data_formats);
	formats_singleton.editor_only = true;
	Engine::get_singleton()->add_singleton(formats_singleton);
	GDREGISTER_INTERNAL_CLASS(CFGEditorFormat);
	GDREGISTER_INTERNAL_CLASS(DataTableEditorFormat);
	_editor_data_formats->register_format(Ref<CFGEditorFormat>(memnew(CFGEditorFormat)));
	_editor_data_formats->register_format(Ref<DataTableEditorFormat>(memnew(DataTableEditorFormat)));

	if (RenderingServer::get_singleton()) {
		// RenderingServer needs to exist for this to succeed.
		Texture3DEditor::init_shaders();
		TextureLayeredEditor::init_shaders();
		TexturePreview::init_shaders();
	}

	// Required as GDExtensions can register docs at init time way before this
	// class is actually instantiated.
	EditorHelp::init_gdext_pointers();

	OS::get_singleton()->benchmark_end_measure("Editor", "Register Types");
}

void unregister_editor_types() {
	OS::get_singleton()->benchmark_begin_measure("Editor", "Unregister Types");

	Texture3DEditor::finish_shaders();
	TextureLayeredEditor::finish_shaders();
	TexturePreview::finish_shaders();

	EditorInspector::set_property_clipboard(EditorInspector::PropertyClipboard::Type::EMPTY, Variant());
	EditorNode::cleanup();
	EditorInterface::free();
	memdelete(_editor_data_formats);
	_editor_data_formats = nullptr;

	if (EditorPaths::get_singleton()) {
		EditorPaths::free();
	}
	EditorStringNames::free();

	OS::get_singleton()->benchmark_end_measure("Editor", "Unregister Types");
}
