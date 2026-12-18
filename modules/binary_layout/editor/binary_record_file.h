/**************************************************************************/
/*  binary_record_file.h                                                  */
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

#include "../binary_layout.h"

#include "core/io/resource_loader.h"

// A binary layout file (`.bin`) in the editor (#873, T7 of #874): the file and its BinaryLayout, nothing more. Loading it reads
// nothing. The layout is the one next to the file (`<name>_binary_layout.tres`, what Serialize As writes) or one set with
// set_layout(). The Tables dock reads and writes the records through BinaryEditorFormat. Editor only, internal.
class BinaryRecordFile : public Resource {
	GDCLASS(BinaryRecordFile, Resource);

	Ref<BinaryLayout> layout;
	String layout_path;

protected:
	static void _bind_methods();

public:
	// The layout file Serialize As writes next to a binary file.
	static String get_default_layout_path(const String &p_path) { return p_path.get_basename() + "_binary_layout.tres"; }

	int64_t get_file_size() const;
	// The layout the records are read with.
	void set_layout(const Ref<BinaryLayout> &p_layout, const String &p_path = String());
	Ref<BinaryLayout> get_layout() const { return layout; }
	String get_layout_path() const { return layout_path; }
};

class ResourceFormatLoaderBinaryRecordFile : public ResourceFormatLoader {
	GDSOFTCLASS(ResourceFormatLoaderBinaryRecordFile, ResourceFormatLoader);

public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	// A `.bin` file is a binary record file only when its layout file `<name>_binary_layout.tres` lies next to it (#873);
	// every other one (a glTF buffer, an inner file) stays an ordinary file.
	virtual bool recognize_path(const String &p_path, const String &p_for_type = String()) const override;
	virtual bool handles_type(const String &p_type) const override;
	virtual String get_resource_type(const String &p_path) const override;
	// Binary files are data, like JSON files: no `*.uid` file next to them.
	virtual ResourceUID::ID get_resource_uid(const String &p_path) const override { return ResourceUID::INVALID_ID; }
	virtual bool has_custom_uid_support() const override { return true; }
};
