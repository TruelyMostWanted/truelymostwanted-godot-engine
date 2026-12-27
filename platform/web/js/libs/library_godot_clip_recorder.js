/**************************************************************************/
/*  library_godot_clip_recorder.js                                        */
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
 * Records the canvas, and the sound of the common output node, with the MediaRecorder of the browser.
 * The browser hands the file over in small parts.
 */
const GodotClipRecorder = {
	$GodotClipRecorder__deps: ['$GodotAudio', '$GodotConfig', '$GodotRuntime'],
	$GodotClipRecorder: {
		PART_MSEC: 250, // At most this much is lost when the game quits during a clip.
		MIN_PARTS: 2, // The first part alone may hold only one or two pictures.
		MIN_PARTS_MSEC: 3000, // A stopped clip waits at most this long for them.

		// The clip that is recorded or saved. Parts of any other clip are thrown away.
		session: null,

		// 0: the browser cannot record, 1: WebM, 2: MP4.
		get_container: function () {
			const recorder = window['MediaRecorder'];
			const canvas = GodotConfig.canvas;
			if (!recorder || !recorder['isTypeSupported'] || !canvas || !canvas['captureStream']) {
				return 0;
			}
			if (recorder['isTypeSupported']('video/webm')) {
				return 1;
			}
			return recorder['isTypeSupported']('video/mp4') ? 2 : 0;
		},

		get_mime_type: function (with_sound) {
			if (GodotClipRecorder.get_container() === 2) {
				return 'video/mp4';
			}
			// The same as on the other platforms, if the browser has it.
			const type = with_sound ? 'video/webm;codecs=vp8,opus' : 'video/webm;codecs=vp8';
			return window['MediaRecorder']['isTypeSupported'](type) ? type : 'video/webm';
		},

		// Before the first click or key the browser plays no sound. Waiting for it would hold back the pictures, too.
		has_sound: function () {
			const ctx = GodotAudio.ctx;
			if (!ctx || !GodotAudio.output || !ctx['createMediaStreamDestination']) {
				return false;
			}
			const activation = navigator['userActivation'];
			return ctx.state === 'running' || (ctx.state === 'suspended' && !!activation && activation['hasBeenActive']);
		},

		// Returns 1 if the browser refuses.
		start: function (id, frames_per_second, bit_rate, with_sound, max_msec, on_data, on_end) {
			GodotClipRecorder.cancel();
			if (GodotClipRecorder.get_container() === 0) {
				return 1;
			}
			const session = {
				recorder: null,
				stream: null,
				output: null,
				sound: null,
				timer: 0,
				stop_timer: 0, // Set while a stopped clip waits for its first parts.
				part_count: 0,
				failed: false,
				queue: Promise.resolve(), // Keeps the parts in their order.
			};
			try {
				session.stream = GodotConfig.canvas['captureStream'](frames_per_second);
				if (with_sound && GodotClipRecorder.has_sound()) {
					session.output = GodotAudio.output;
					session.sound = GodotAudio.ctx['createMediaStreamDestination'](); // Two channels.
					session.output.connect(session.sound);
					session.sound['stream']['getAudioTracks']().forEach((track) => session.stream['addTrack'](track));
				}
				const recorder = new window['MediaRecorder'](session.stream, {
					'mimeType': GodotClipRecorder.get_mime_type(!!session.sound),
					'videoBitsPerSecond': bit_rate,
				});
				session.recorder = recorder;
				recorder['ondataavailable'] = function (event) {
					GodotClipRecorder.add_part(session, id, event['data'], on_data);
				};
				recorder['onerror'] = function (event) {
					GodotRuntime.error('The browser stopped recording the clip.', event['error']);
					session.failed = true;
					GodotClipRecorder.stop_recorder(session);
				};
				recorder['onstop'] = function () {
					GodotClipRecorder.release(session);
					session.queue.then(function () {
						if (GodotClipRecorder.session === session) {
							GodotClipRecorder.session = null;
							on_end(id, session.failed ? 1 : 0);
						}
					});
				};
				recorder['start'](GodotClipRecorder.PART_MSEC);
			} catch (e) {
				GodotRuntime.error('The browser cannot record a clip.', e);
				GodotClipRecorder.release(session);
				return 1;
			}
			// The game stands still in a hidden tab, but the browser would record on.
			session.timer = setTimeout(() => GodotClipRecorder.stop(session), max_msec);
			GodotClipRecorder.session = session;
			return 0;
		},

		add_part: function (session, id, blob, on_data) {
			if (!blob || blob['size'] === 0) {
				return;
			}
			session.part_count++;
			if (session.stop_timer && session.part_count >= GodotClipRecorder.MIN_PARTS) {
				GodotClipRecorder.stop_recorder(session);
			}
			session.queue = session.queue.then(() => blob['arrayBuffer']()).then(function (buffer) {
				if (GodotClipRecorder.session !== session || session.failed) {
					return;
				}
				const bytes = new Uint8Array(buffer);
				const ptr = GodotRuntime.malloc(bytes.length);
				HEAPU8.set(bytes, ptr);
				on_data(id, ptr, bytes.length);
				GodotRuntime.free(ptr);
			}).catch(function (e) {
				GodotRuntime.error('Cannot read a part of the clip.', e);
				session.failed = true;
			});
		},

		// The first clip of a page needs about a second until its first part comes. Stopped before that, it would
		// be empty. So a clip that is stopped early runs on for a moment.
		stop: function (session) {
			if (session.part_count >= GodotClipRecorder.MIN_PARTS) {
				GodotClipRecorder.stop_recorder(session);
			} else if (!session.stop_timer) {
				session.stop_timer = setTimeout(() => GodotClipRecorder.stop_recorder(session), GodotClipRecorder.MIN_PARTS_MSEC);
			}
		},

		stop_recorder: function (session) {
			if (session.recorder && session.recorder['state'] !== 'inactive') {
				session.recorder['stop'](); // The last part and `onstop` follow.
			}
		},

		release: function (session) {
			clearTimeout(session.timer);
			clearTimeout(session.stop_timer);
			if (session.sound) {
				session.output.disconnect(session.sound);
				session.sound = null;
			}
			if (session.stream) {
				session.stream['getTracks']().forEach((track) => track['stop']());
				session.stream = null;
			}
		},

		cancel: function () {
			const session = GodotClipRecorder.session;
			if (session) {
				GodotClipRecorder.session = null;
				GodotClipRecorder.stop_recorder(session);
				GodotClipRecorder.release(session);
			}
		},
	},

	godot_js_clip_recorder_container_get__proxy: 'sync',
	godot_js_clip_recorder_container_get__sig: 'i',
	godot_js_clip_recorder_container_get: function () {
		return GodotClipRecorder.get_container();
	},

	godot_js_clip_recorder_start__proxy: 'sync',
	godot_js_clip_recorder_start__sig: 'iiiiiiii',
	godot_js_clip_recorder_start: function (p_clip_id, p_frames_per_second, p_bit_rate, p_with_sound, p_max_msec, p_data_callback, p_end_callback) {
		const on_data = GodotRuntime.get_func(p_data_callback);
		const on_end = GodotRuntime.get_func(p_end_callback);
		return GodotClipRecorder.start(p_clip_id, p_frames_per_second, p_bit_rate, p_with_sound !== 0, p_max_msec, on_data, on_end);
	},

	godot_js_clip_recorder_stop__proxy: 'sync',
	godot_js_clip_recorder_stop__sig: 'v',
	godot_js_clip_recorder_stop: function () {
		if (GodotClipRecorder.session) {
			GodotClipRecorder.stop(GodotClipRecorder.session);
		}
	},

	godot_js_clip_recorder_cancel__proxy: 'sync',
	godot_js_clip_recorder_cancel__sig: 'v',
	godot_js_clip_recorder_cancel: function () {
		GodotClipRecorder.cancel();
	},
};

autoAddDeps(GodotClipRecorder, '$GodotClipRecorder');
mergeInto(LibraryManager.library, GodotClipRecorder);
