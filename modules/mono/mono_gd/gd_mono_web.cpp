/**************************************************************************/
/*  gd_mono_web.cpp                                                       */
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

#include "gd_mono_web.h"

#ifdef WEB_ENABLED

extern "C" {
// Made by Godot.SourceGenerators in the C# game.
bool godotsharp_game_main_init(void *p_godot_dll_handle, GDMonoCache::ManagedCallbacks *r_managed_callbacks,
		const void **p_interop_funcs, int32_t p_interop_funcs_size);

// GodotSharp names this function of Windows. On the web it is never called,
// but the link needs every name, because the whole program is put together ahead of time.
void *GetModuleHandle(const void *p_module_name) {
	return nullptr;
}
}

bool GDMonoWeb::initialize_game(void *p_godot_dll_handle, GDMonoCache::ManagedCallbacks *r_managed_callbacks,
		const void **p_interop_funcs, int32_t p_interop_funcs_size) {
	return godotsharp_game_main_init(p_godot_dll_handle, r_managed_callbacks, p_interop_funcs, p_interop_funcs_size);
}

#endif // WEB_ENABLED
