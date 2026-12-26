/**************************************************************************/
/*  load_request.h                                                        */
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

#pragma once

#include "core/io/data_result.h"
#include "core/io/files_manifest.h"
#include "core/io/preloads.h"
#include "core/io/resource.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"
#include "scene/resources/packed_scene.h"

class SceneInstantiation;
struct DataJob;

// One request for everything that loads: resources (with their dependencies), the files of a
// `FilesManifest`, `Preloads`, scenes built in slices, spawned nodes and custom steps of the game. A step is again a
// `LoadRequest`.
// Event-driven: the counts change only when a file, a load step inside a file or a custom unit
// completes; the signals are emitted on the main thread, at most once per request and flush.
class LoadRequest : public RefCounted {
	GDCLASS(LoadRequest, RefCounted);

	friend class DataRequests;

public:
	enum Kind {
		KIND_GROUP,
		KIND_RESOURCE,
		KIND_MANIFEST,
		KIND_PRELOADS,
		KIND_CUSTOM,
		KIND_SCENE,
		KIND_SPAWN,
		KIND_DATA_READ,
		KIND_DATA_WRITE,
		KIND_MAX,
	};

	enum State {
		STATE_IDLE,
		STATE_RUNNING,
		STATE_FINISHED,
		STATE_FAILED,
		STATE_CANCELED,
		STATE_MAX,
	};

	enum WeightMode {
		WEIGHT_MODE_COUNT,
		WEIGHT_MODE_PROFILE,
		WEIGHT_MODE_CUSTOM,
		WEIGHT_MODE_MAX,
	};

	// Internal: the files of a step, collected off the main thread (with threads) or in a slice (without).
	struct CollectJob;

private:
	// One file of a resource, manifest or preloads step (one slot of the step).
	struct File {
		String path; // Local path, as the load task reports it.
		String type_hint;
		Ref<Resource> resource;
		int64_t size = 0; // Bytes, only read with `weigh_files_by_size`.
		int steps_done = 0; // Load steps inside the file, reported by the loader.
		int steps_total = 0;
		Error error = OK;
		bool dependency = false; // Loaded by the load of the main file, not requested by the step.
		bool requested = false; // A threaded request is held until `load_threaded_get()`.
		bool done = false;
	};

	StringName step_name;
	Kind kind = KIND_GROUP;
	State state = STATE_IDLE;
	String status_text;
	bool indeterminate = false;
	float weight = 1.0f;
	WeightMode weight_mode = WEIGHT_MODE_COUNT;
	bool weigh_files_by_size = false;
	bool keep_finished_steps = true;
	String timing_profile;
	Error error = OK;

	LoadRequest *parent = nullptr;
	LocalVector<Ref<LoadRequest>> steps;
	HashMap<StringName, double> profile; // Step name -> milliseconds of the last run.
	uint64_t start_usec = 0;
	double duration_msec = 0.0;
	bool dirty = false; // Queued for the next flush.
	float ratio_floor = 0.0f; // The ratio of the last `changed`: the bar does not go back while running.
	// Steps that left the group (`keep_finished_steps` off) still count.
	double retired_units = 0.0;
	int retired_completed = 0;
	int retired_count = 0;
	double retired_weight = 0.0;
	HashMap<StringName, double> retired_durations;

	// Resource, manifest and preloads steps.
	String source_path;
	String source_type_hint;
	Ref<FilesManifest> manifest;
	Ref<Preloads> preloads;
	LocalVector<Pair<String, String>> preload_keys;
	LocalVector<File> files;
	uint32_t files_done = 0;
	int64_t total_bytes = 0;
	Error collect_error = OK;
	bool collecting = false; // The files are being collected (worker task, or the first slice without threads).
	CollectJob *pending_collect = nullptr; // Without threads: collected in the first slice.

	// Custom steps.
	int completed_units = 0;
	int total_units = 0;
	Error custom_error = OK;
	Ref<DataResult> custom_result;

	// Scene and spawn steps: built on the main thread, in slices of the frame budget.
	Ref<PackedScene> scene;
	ObjectID target; // The parent of the built nodes.
	Callable setup;
	SceneInstantiation *instantiation = nullptr;
	ObjectID built_root; // The root of a built scene.
	int built_count = 0; // Nodes of a scene, instances of a spawn.
	int build_total = 0;
	uint64_t build_usec = 0; // Time spent on the units so far: sizes the batches and the last unit of a scene.
	bool built = false;
	Error build_error = OK;

	// Data requests, made and run by `DataRequests`.
	DataJob *data = nullptr;
	int32_t frame_budget_msec = 0; // 0: of the group, then the project setting.

	static void _load_task_notify(const String &p_local_path, int p_step, int p_steps, Error p_error, bool p_finished);
	static void _queue_flush();
	static void _queue_build(const Ref<LoadRequest> &p_request);
	static void _push_units(ObjectID p_request, int p_units);
	static void _collect_task(void *p_userdata);
	static void _collect(CollectJob *p_job);
	static void _add_dependencies(const String &p_path, HashSet<String> &r_seen, LocalVector<File> &r_files);
#ifndef THREADS_ENABLED
	static void _step_files();
	static void _schedule_step();
	static bool _step_one();
#endif
	enum BuildResult {
		BUILD_DONE,
		BUILD_MORE,
		BUILD_NEXT_SLICE, // The next unit does not fit into this slice.
	};

	static void _schedule_build();
	static void _build_frame();
	static bool _build_slice();
	static void _drop_builds();
	static void _watch_quit();
	static void _release_all();
	static void _release(bool p_get);

	Ref<LoadRequest> _add_step(const Ref<LoadRequest> &p_step, const StringName &p_name, const String &p_fallback_name);
	StringName _unique_name(const String &p_base) const;
	int _get_depth() const;
	bool _is_weighed_by_size() const;
	void _begin();
	void _start_collect();
	void _apply_collected(CollectJob *p_job);
	void _request_files();
	void _retire_step(const Ref<LoadRequest> &p_step);
	float _compute_ratio() const;
	float _get_uncapped_ratio() const; // Like get_ratio(), without the cap below 1.0 while running.
	void _finish_file(uint32_t p_file, Error p_error, const Ref<Resource> &p_resource = Ref<Resource>());
	void _unwait(uint32_t p_file);
	void _start_build();
	BuildResult _build_units(uint64_t p_left_usec, bool p_first);
	bool _add_built(Node *p_node);
	void _end_build(Error p_error);
	void _end_data(const Ref<DataResult> &p_result);
	bool _is_data() const { return kind == KIND_DATA_READ || kind == KIND_DATA_WRITE; }
	int _get_group_count(bool p_total) const; // What this step adds to the counts of its group.
	int _get_budget_msec() const;
	void _print_unheard_error() const;
	void _mark_dirty();
	void _update_state();
	void _load_profile();
	void _save_profile() const;
	void _get_units(double &r_done, double &r_total) const;
	bool _is_done() const;

protected:
	static void _bind_methods();

public:
	static void initialize();
	static void finalize();
	// Applies the events of the load threads and emits the signals; queued on the main message queue by itself.
	static void flush_events();
	static Ref<LoadRequest> create_custom(const StringName &p_name, int p_total = 1, int p_completed = 0);

	Ref<LoadRequest> add_resource(const String &p_path, const String &p_type_hint = String(), const StringName &p_name = StringName());
	Ref<LoadRequest> add_manifest(const Ref<FilesManifest> &p_manifest, const StringName &p_name = StringName());
	Ref<LoadRequest> add_preloads(const Ref<Preloads> &p_preloads, const StringName &p_name = StringName());
	Ref<LoadRequest> add_scene(const String &p_path, Node *p_parent = nullptr, const StringName &p_name = StringName());
	Ref<LoadRequest> add_spawn(const Ref<PackedScene> &p_scene, int p_count, Node *p_parent, const Callable &p_setup = Callable(), const StringName &p_name = StringName());
	Ref<LoadRequest> add_custom(const StringName &p_name, int p_total = 1);
	Ref<LoadRequest> add_request(const Ref<LoadRequest> &p_request, const StringName &p_name = StringName());

	void start();
	void cancel();
	// Custom steps only; any thread.
	void complete_unit(int p_count = 1);
	// Custom steps only; main thread.
	void finish(Error p_error = OK, const Ref<DataResult> &p_result = Ref<DataResult>());

	StringName get_name() const;
	Kind get_kind() const;
	State get_state() const;
	Error get_error() const;
	Ref<DataResult> get_result() const;
	bool is_finished() const;
	bool is_running() const;

	void set_status_text(const String &p_text);
	String get_status_text() const;
	void set_indeterminate(bool p_indeterminate);
	bool is_indeterminate() const;
	void set_weight(float p_weight);
	float get_weight() const;
	void set_weight_mode(WeightMode p_mode);
	WeightMode get_weight_mode() const;
	void set_weigh_files_by_size(bool p_enabled);
	bool is_weigh_files_by_size() const;
	void set_keep_finished_steps(bool p_keep);
	bool is_keep_finished_steps() const;
	void set_timing_profile(const String &p_path);
	String get_timing_profile() const;
	void set_frame_budget_msec(int p_msec);
	int get_frame_budget_msec() const;

	void set_completed_count(int p_count);
	int get_completed_count() const;
	void set_total_count(int p_count);
	int get_total_count() const;
	float get_ratio() const;

	Ref<LoadRequest> get_step(const StringName &p_name) const;
	TypedArray<LoadRequest> get_steps() const;
	Ref<LoadRequest> get_current_step() const;
	String get_current_status_text() const;
	Ref<Resource> get_resource(const String &p_path) const;
	Dictionary get_resources() const;
	Node *get_node() const;

	~LoadRequest();
};

VARIANT_ENUM_CAST(LoadRequest::Kind);
VARIANT_ENUM_CAST(LoadRequest::State);
VARIANT_ENUM_CAST(LoadRequest::WeightMode);
