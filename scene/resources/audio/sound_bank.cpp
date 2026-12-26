/**************************************************************************/
/*  sound_bank.cpp                                                        */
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

#include "sound_bank.h"

#include "core/object/class_db.h"

void SoundBank::set_sounds(const TypedDictionary<StringName, AudioStream> &p_sounds) {
	// Entries without a name or a sound are kept: the inspector creates them first.
	sounds = p_sounds;
	emit_changed();
}

void SoundBank::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_sounds", "sounds"), &SoundBank::set_sounds);
	ClassDB::bind_method(D_METHOD("get_sounds"), &SoundBank::get_sounds);

	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "sounds", PROPERTY_HINT_DICTIONARY_TYPE, "StringName;AudioStream"), "set_sounds", "get_sounds");
}
