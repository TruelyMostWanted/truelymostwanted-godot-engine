/**************************************************************************/
/*  resource_saver.h                                                      */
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

#include "core/io/resource.h"
#include "core/object/gdvirtual.gen.h"
#include "core/os/mutex.h"

class FileAccess;
class SaveRequest;

class ResourceFormatSaver : public RefCounted {
	GDCLASS(ResourceFormatSaver, RefCounted);

protected:
	static void _bind_methods();

	GDVIRTUAL3R(Error, _save, Ref<Resource>, String, uint32_t)
	GDVIRTUAL2R(Error, _set_uid, String, ResourceUID::ID)
	GDVIRTUAL1RC(bool, _recognize, Ref<Resource>)
	GDVIRTUAL1RC(Vector<String>, _get_recognized_extensions, Ref<Resource>)
	GDVIRTUAL2RC(bool, _recognize_path, Ref<Resource>, String)

public:
	virtual Error save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags = 0);
	// C++ only (#692): serializes into p_file what save() writes to p_path, for a threaded save. A saver that
	// compresses under FLAG_COMPRESS writes the uncompressed stream and sets r_compression_magic; the caller then
	// writes it with FileAccessCompressed::write_compressed(), DEFAULT_MODE and DEFAULT_BLOCK_SIZE.
	// ERR_UNAVAILABLE: this saver writes only by path.
	virtual Error save_to_file(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags, const Ref<FileAccess> &p_file, String &r_compression_magic) { return ERR_UNAVAILABLE; }
	virtual Error set_uid(const String &p_path, ResourceUID::ID p_uid);
	virtual bool recognize(const Ref<Resource> &p_resource) const;
	virtual void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const;
	virtual bool recognize_path(const Ref<Resource> &p_resource, const String &p_path) const;

	virtual ~ResourceFormatSaver() {}
};

typedef void (*ResourceSavedCallback)(Ref<Resource> p_resource, const String &p_path);
typedef ResourceUID::ID (*ResourceSaverGetResourceIDForPath)(const String &p_path, bool p_generate);

// Immutable snapshot of the registered format savers, in lookup order (first match wins).
// Copying it is cheap: the list is copy-on-write and shared with every copy until a change replaces it.
// Keep it a struct, so that lookup data built from the same formats can be added later.
struct ResourceSaverFormatSnapshot {
	Vector<Ref<ResourceFormatSaver>> formats;

	const Ref<ResourceFormatSaver> *begin() const { return formats.ptr(); }
	const Ref<ResourceFormatSaver> *end() const { return formats.ptr() + formats.size(); }
};

class ResourceSaver {
	friend class SaveRequest;

	// Registered formats, without a size limit. Every change builds a new snapshot under `savers_mutex`.
	// Readers take the current snapshot from `_get_savers()` and iterate it without a lock,
	// so other threads may add or remove formats meanwhile.
	static ResourceSaverFormatSnapshot savers;
	static Mutex savers_mutex;
	static ResourceSaverFormatSnapshot _get_savers();
	static bool timestamp_on_save;
	static ResourceSavedCallback save_callback;
	static ResourceSaverGetResourceIDForPath save_get_id_for_path;

	static Ref<ResourceFormatSaver> _find_custom_resource_format_saver(const String &p_path);

public:
	enum SaverFlags {
		FLAG_NONE = 0,
		FLAG_RELATIVE_PATHS = 1,
		FLAG_BUNDLE_RESOURCES = 2,
		FLAG_CHANGE_PATH = 4,
		FLAG_OMIT_EDITOR_PROPERTIES = 8,
		FLAG_SAVE_BIG_ENDIAN = 16,
		FLAG_COMPRESS = 32,
		FLAG_REPLACE_SUBRESOURCE_PATHS = 64,
	};

	static Error save(RequiredParam<Resource> p_resource, const String &p_path = "", uint32_t p_flags = (uint32_t)FLAG_NONE);
	// Serializes at the call; a worker writes `<path>.tmp` and replaces the target (#692). Main thread only.
	static Ref<SaveRequest> save_threaded_request(const Ref<Resource> &p_resource, const String &p_path = "", uint32_t p_flags = (uint32_t)FLAG_NONE);
	// At quit, after ResourceLoader::clear_thread_load_tasks(): waits for running and pending threaded saves.
	static void clear_threaded_save_tasks();
	static void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions);
	static void add_resource_format_saver(Ref<ResourceFormatSaver> p_format_saver, bool p_at_front = false);
	static void remove_resource_format_saver(Ref<ResourceFormatSaver> p_format_saver);

	static Error set_uid(const String &p_path, ResourceUID::ID p_uid);

	static void set_timestamp_on_save(bool p_timestamp) { timestamp_on_save = p_timestamp; }
	static bool get_timestamp_on_save() { return timestamp_on_save; }

	// Truely (#3294): the class name in the head of a resource file. While C# does not run, only the loaded file knows it.
	static void remember_script_class(const Ref<Resource> &p_resource, const String &p_script_class);
	static String get_script_class(const Ref<Resource> &p_resource);
	static ResourceUID::ID get_resource_id_for_path(const String &p_path, bool p_generate = false);

	static void set_save_callback(ResourceSavedCallback p_callback);
	static void set_get_resource_id_for_path(ResourceSaverGetResourceIDForPath p_callback);

	static bool add_custom_resource_format_saver(const String &p_script_path);
	static void add_custom_savers();
	static void remove_custom_savers();
};
