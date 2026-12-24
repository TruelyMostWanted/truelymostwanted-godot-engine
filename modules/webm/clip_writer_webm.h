/**************************************************************************/
/*  clip_writer_webm.h                                                    */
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

#include "servers/movie_writer/clip_writer.h"

#ifdef WEBM_ENCODER_ENABLED

// Writes a WebM: pictures as VP8, sound as Opus (two channels, 48 kHz), with a table of contents.
//
// - `Settings::quality` sets the bit rate of the pictures: about 0.5 MiB per second at 0.75 and 1280 x 720.
// - Times are rounded to 1 ms. A picture in the same millisecond as the one before is left out.
// - The first picture is shown from the start of the clip, so the clip never starts without one.
// - A player can start at a key picture only. There is one at least every two seconds, if there are pictures.
// - A WebM is ordered by time. So a picture waits in memory, encoded, until the sound has reached it, and the other way around:
//   with sound, give both to the writer side by side. If no picture comes for four seconds of sound, as from a minimized
//   window, the last one is repeated. So never more than that waits.
class ClipWriterWebM : public ClipWriter {
	// The encoders and the file format. Only the .cpp knows them, because only this module finds their headers.
	struct Encoders;

	Encoders *encoders = nullptr;

	Error _open_picture_encoder();
	Error _open_sound_encoder();
	Error _open_tracks();
	void _convert_picture(const uint8_t *p_pixels);
	Error _encode_picture(uint64_t p_time_msec);
	Error _encode_sound(bool p_last);
	Error _store_packets(bool p_last, uint64_t p_end_msec);

protected:
	virtual Error write_begin() override;
	virtual Error write_picture(const ClipPicture &p_picture) override;
	virtual Error write_audio(const AudioFrame *p_frames, int p_frame_count) override;
	virtual Error write_end(uint64_t p_end_usec) override;

public:
	static ClipWriter *create_webm() { return memnew(ClipWriterWebM); }

	virtual ~ClipWriterWebM() override;
};

#endif // WEBM_ENCODER_ENABLED
