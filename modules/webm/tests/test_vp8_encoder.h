/**************************************************************************/
/*  test_vp8_encoder.h                                                    */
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

#include "tests/test_macros.h"

#ifdef WEBM_ENCODER_ENABLED

// Without this, the headers define one static function per setting. MSVC warns about each unused one (C4505).
#define VPX_DISABLE_CTRL_TYPECHECKS 1
#include <thirdparty/libvpx/vpx/vp8cx.h>
#include <thirdparty/libvpx/vpx/vpx_encoder.h>

namespace TestVP8Encoder {

TEST_CASE("[ClipRecording] The VP8 encoder takes one picture and gives data back") {
	const unsigned int size = 64;

	unsigned int thread_count = 1;
	SUBCASE("With one thread") {
		thread_count = 1;
	}
	SUBCASE("With four threads") {
		thread_count = 4;
	}

	vpx_codec_enc_cfg_t config;
	REQUIRE(vpx_codec_enc_config_default(vpx_codec_vp8_cx(), &config, 0) == VPX_CODEC_OK);
	config.g_w = size;
	config.g_h = size;
	config.g_threads = thread_count;
	config.g_lag_in_frames = 0; // The live mode allows nothing else.

	vpx_codec_ctx_t encoder;
	REQUIRE(vpx_codec_enc_init(&encoder, vpx_codec_vp8_cx(), &config, 0) == VPX_CODEC_OK);
	CHECK(vpx_codec_control(&encoder, VP8E_SET_CPUUSED, -8) == VPX_CODEC_OK);

	vpx_image_t picture;
	REQUIRE(vpx_img_alloc(&picture, VPX_IMG_FMT_I420, size, size, 16) != nullptr);
	for (int plane = VPX_PLANE_Y; plane <= VPX_PLANE_V; plane++) {
		const unsigned int plane_size = plane == VPX_PLANE_Y ? size : size / 2;
		for (unsigned int y = 0; y < plane_size; y++) {
			for (unsigned int x = 0; x < plane_size; x++) {
				picture.planes[plane][y * picture.stride[plane] + x] = uint8_t(x * 3 + y);
			}
		}
	}

	CHECK(vpx_codec_encode(&encoder, &picture, 0, 1, 0, VPX_DL_REALTIME) == VPX_CODEC_OK);

	int packet_count = 0;
	vpx_codec_iter_t iterator = nullptr;
	while (const vpx_codec_cx_pkt_t *packet = vpx_codec_get_cx_data(&encoder, &iterator)) {
		if (packet->kind != VPX_CODEC_CX_FRAME_PKT) {
			continue;
		}
		packet_count++;
		CHECK((packet->data.frame.flags & VPX_FRAME_IS_KEY) != 0);

		// The header of a key frame (RFC 6386, section 9.1): 3 bytes, the start code, width and height.
		REQUIRE(packet->data.frame.sz > 10);
		const uint8_t *data = static_cast<const uint8_t *>(packet->data.frame.buf);
		CHECK((data[0] & 1) == 0);
		CHECK(data[3] == 0x9d);
		CHECK(data[4] == 0x01);
		CHECK(data[5] == 0x2a);
		CHECK((data[6] | (data[7] << 8)) == int(size));
		CHECK((data[8] | (data[9] << 8)) == int(size));
	}
	CHECK(packet_count == 1);

	vpx_img_free(&picture);
	CHECK(vpx_codec_destroy(&encoder) == VPX_CODEC_OK);
}

} // namespace TestVP8Encoder

#endif // WEBM_ENCODER_ENABLED
