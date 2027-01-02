/**************************************************************************/
/*  library_godot_dotnet.js                                               */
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

/**
 * What .NET asks the browser for: random numbers, timers and a later moment for its background work.
 * In a normal .NET program its own `dotnet.js` does this. Here .NET is a part of the engine.
 *
 * Origin: the functions are those of https://github.com/godotengine/godot/pull/127107 by dmkk3r, with other names and comments.
 */
/* global _SystemJS_ExecuteBackgroundJobCallback, _SystemJS_ExecuteFinalizationCallback, _SystemJS_ExecuteTimerCallback */

const GodotDotNet = {
	$GodotDotNet: {
		timerHandle: 0,
	},

	SystemJS_RandomBytes__sig: 'ipi',
	SystemJS_RandomBytes: function (bufferPtr, bufferLength) {
		const start = bufferPtr >>> 0;
		const view = HEAPU8.subarray(start, start + bufferLength);
		for (let offset = 0; offset < bufferLength; offset += 65536) {
			const chunkLength = Math.min(bufferLength - offset, 65536);
			globalThis.crypto.getRandomValues(view.subarray(offset, offset + chunkLength));
		}
		return 0;
	},

	SystemJS_ScheduleBackgroundJob__deps: ['SystemJS_ExecuteBackgroundJobCallback'],
	SystemJS_ScheduleBackgroundJob: function () {
		globalThis.setTimeout(function () {
			_SystemJS_ExecuteBackgroundJobCallback();
		}, 0);
	},

	SystemJS_ScheduleFinalization__deps: ['SystemJS_ExecuteFinalizationCallback'],
	SystemJS_ScheduleFinalization: function () {
		globalThis.setTimeout(function () {
			_SystemJS_ExecuteFinalizationCallback();
		}, 0);
	},

	SystemJS_ScheduleTimer__deps: ['$GodotDotNet', 'SystemJS_ExecuteTimerCallback'],
	SystemJS_ScheduleTimer: function (shortestDueTimeMs) {
		if (GodotDotNet.timerHandle) {
			globalThis.clearTimeout(GodotDotNet.timerHandle);
			GodotDotNet.timerHandle = 0;
		}
		GodotDotNet.timerHandle = globalThis.setTimeout(function () {
			GodotDotNet.timerHandle = 0;
			_SystemJS_ExecuteTimerCallback();
		}, shortestDueTimeMs);
	},

	// Debuggers and profilers of .NET cannot connect to a game in the browser.
	SystemJS_ScheduleDiagnosticServer: function (_timeoutMs) {},

	// The name of a method for the trace of an error: not known here.
	SystemJS_GetMethodName: function () {
		return 0;
	},

	__coreclr_wasm_rtlrestorecontext_tag: null,
};

mergeInto(LibraryManager.library, GodotDotNet);
