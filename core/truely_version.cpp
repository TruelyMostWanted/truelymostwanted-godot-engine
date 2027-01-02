/**************************************************************************/
/*  truely_version.cpp                                                    */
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

#include "truely_version.h"

// Only this file includes the stage, so a new number of the development pipeline compiles one file.
#include "core/truely_version_stage.gen.h"

String truely_version_format(const String &p_stage, const String &p_module_config, const String &p_hash) {
	String label = TRUELY_VERSION_FULL_NAME;
	if (!p_stage.is_empty()) {
		label += "-" + p_stage;
	}
	// Always with the patch number, unlike GODOT_VERSION_NUMBER.
	label += " (Godot " GODOT_VERSION_BRANCH "." _MKSTR(GODOT_VERSION_PATCH) "-" GODOT_VERSION_STATUS;
	label += p_module_config.replace(".mono", ".dotnet").replace(".", "-") + ")";
	if (!p_hash.is_empty()) {
		label += " [" + p_hash.left(9) + "]";
	}
	return label;
}

String truely_version_label() {
	String config = GODOT_VERSION_MODULE_CONFIG;
#ifdef REAL_T_IS_DOUBLE
	config += ".double";
#endif
	return truely_version_format(TRUELY_VERSION_STAGE, config, GODOT_VERSION_HASH);
}

String truely_version_download_url() {
	const String releases = "https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/releases";
	const String stage = String(TRUELY_VERSION_STAGE).to_lower();
	if (stage.is_empty() || stage.begins_with("dev")) {
		return releases;
	}
	// The same tag as in .github/workflows/truely_release.yml: truely-0.5.0-beta1-godot4.8.
	String tag = "truely-" TRUELY_VERSION_NUMBER;
	if (stage != "stable") {
		tag += "-" + stage;
	}
	tag += "-godot" GODOT_VERSION_NUMBER;
	const String status = GODOT_VERSION_STATUS;
	if (status != "stable") {
		tag += "-" + status;
	}
	return releases + "/tag/" + tag;
}
