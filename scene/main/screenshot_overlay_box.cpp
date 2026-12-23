/**************************************************************************/
/*  screenshot_overlay_box.cpp                                            */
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

#include "screenshot_overlay_box.h"

#include "scene/resources/font.h"
#include "scene/resources/text_paragraph.h"
#include "servers/text/text_server.h"

// The numbers of a picture whose shorter side has 720 pixels.
static constexpr float OVERLAY_BOX_IMAGE_SIDE = 720.0;
static constexpr float OVERLAY_BOX_FONT_SIZE = 16.0;
static constexpr float OVERLAY_BOX_MARGIN = 8.0; // Around the box and inside of it.
static constexpr int OVERLAY_BOX_MIN_FONT_SIZE = 8;
static constexpr int OVERLAY_BOX_ALPHA = 191; // 75 %: white letters have a contrast of 10 to 1 on a white picture.

static const char *OVERLAY_BOX_SEPARATOR = " | ";
static const char *OVERLAY_BOX_DOTS = " ...";

// `r_pixel` is RGBA8.
static _FORCE_INLINE_ void _blend_overlay_pixel(uint8_t *r_pixel, const uint8_t *p_color, uint32_t p_alpha) {
	const uint32_t below = r_pixel[3] * (255 - p_alpha);
	const uint32_t total = p_alpha * 255 + below;
	if (p_alpha == 0 || total == 0) {
		return;
	}
	for (int i = 0; i < 3; i++) {
		r_pixel[i] = (p_color[i] * p_alpha * 255 + r_pixel[i] * below + total / 2) / total;
	}
	r_pixel[3] = (total + 127) / 255;
}

static Ref<TextLine> _shape_overlay_row(const String &p_text, const Ref<Font> &p_font, int p_font_size, TextServer::Direction p_direction = TextServer::DIRECTION_AUTO) {
	Ref<TextLine> line;
	line.instantiate();
	line->set_direction(p_direction);
	line->add_string(p_text.is_empty() ? String(" ") : p_text, p_font, p_font_size); // An empty row has a height, too.
	return line;
}

// The pixels of the glyph come from the images of the text server. The model is `TextServerAdvanced::_font_draw_glyph()`.
static void _draw_overlay_glyph(uint8_t *r_pixels, const Size2i &p_size, const Glyph &p_glyph, const Vector2 &p_position) {
	if (!p_glyph.font_rid.is_valid() || p_glyph.index == 0) {
		return; // No font has this letter, or it cannot be seen.
	}
	const RID font = p_glyph.font_rid;
	const Vector2i font_size(p_glyph.font_size, 0);
	const bool is_msdf = TS->font_is_multichannel_signed_distance_field(font);

	// Small letters have images of their own for a quarter or a half of a pixel.
	int64_t index = p_glyph.index & 0xffffff;
	float x = p_position.x;
	int steps = 0;
	const TextServer::SubpixelPositioning positioning = TS->font_get_subpixel_positioning(font);
	const bool is_auto = positioning == TextServer::SUBPIXEL_POSITIONING_AUTO;
	if (positioning == TextServer::SUBPIXEL_POSITIONING_ONE_QUARTER || (is_auto && p_glyph.font_size <= TextServer::SUBPIXEL_POSITIONING_ONE_QUARTER_MAX_SIZE)) {
		steps = 4;
	} else if (positioning == TextServer::SUBPIXEL_POSITIONING_ONE_HALF || (is_auto && p_glyph.font_size <= TextServer::SUBPIXEL_POSITIONING_ONE_HALF_MAX_SIZE)) {
		steps = 2;
	}
	int64_t texture_index = -1;
	if (steps > 0 && !is_msdf) {
		x += 0.5f / steps;
		const int64_t shifted_index = index | (int64_t(steps * (x - Math::floor(x))) << 27);
		texture_index = TS->font_get_glyph_texture_idx(font, font_size, shifted_index);
		if (texture_index >= 0) {
			index = shifted_index;
		}
	}
	if (texture_index < 0) { // Fonts that are made of images have no shifted ones.
		texture_index = TS->font_get_glyph_texture_idx(font, font_size, index);
	}
	if (texture_index < 0) {
		return; // A space.
	}

	const Ref<Image> atlas = TS->font_get_texture_image(font, font_size, texture_index); // Not a copy: only read it.
	const Rect2i source = Rect2i(TS->font_get_glyph_uv_rect(font, font_size, index));
	const Size2i size = Size2i(TS->font_get_glyph_size(font, font_size, index).round());
	if (atlas.is_null() || !source.has_area() || size.x <= 0 || size.y <= 0) {
		return;
	}
	const bool is_colored = atlas->get_format() == Image::FORMAT_RGBA8;
	const bool is_lcd = is_colored && !is_msdf && TS->font_get_antialiasing(font) == TextServer::FONT_ANTIALIASING_LCD;
	Ref<Image> glyph = atlas->get_region(source);
	glyph->convert(Image::FORMAT_RGBA8);
	if (size != source.size) {
		glyph->resize(size.x, size.y, is_msdf ? Image::INTERPOLATE_BILINEAR : Image::INTERPOLATE_TRILINEAR);
	}
	const float msdf_range = is_msdf ? float(TS->font_get_msdf_pixel_range(font)) * p_glyph.font_size / TS->font_get_msdf_size(font) : 0.0f;

	const Vector2i position = Vector2i((Vector2(Math::floor(x), Math::floor(p_position.y)) + TS->font_get_glyph_offset(font, font_size, index)).round());
	const uint8_t white[3] = { 255, 255, 255 };
	const uint8_t *glyph_pixels = glyph->ptr();
	for (int row = MAX(0, -position.y); row < MIN(size.y, p_size.y - position.y); row++) {
		for (int column = MAX(0, -position.x); column < MIN(size.x, p_size.x - position.x); column++) {
			const uint8_t *color = &glyph_pixels[(row * size.x + column) * 4];
			uint32_t alpha = color[3];
			if (is_msdf) {
				const int median = MAX(MIN(color[0], color[1]), MIN(MAX(color[0], color[1]), color[2]));
				alpha = uint32_t(CLAMP((median / 255.0f - 0.5f) * msdf_range + 0.5f, 0.0f, 1.0f) * 255.0f);
				color = white;
			} else if (is_lcd) { // One value for each color of the screen. A picture has no such screen.
				alpha = (color[0] + color[1] + color[2]) / 3;
				color = white;
			}
			_blend_overlay_pixel(&r_pixels[((position.y + row) * p_size.x + position.x + column) * 4], color, alpha);
		}
	}
}

int ScreenshotOverlayBox::get_font_size(const Size2i &p_image_size, float p_text_scale) {
	const float image_scale = MIN(p_image_size.x, p_image_size.y) / OVERLAY_BOX_IMAGE_SIDE;
	return MAX(OVERLAY_BOX_MIN_FONT_SIZE, int(Math::round(OVERLAY_BOX_FONT_SIZE * image_scale * p_text_scale)));
}

static int _get_overlay_margin(int p_font_size) {
	return int(Math::round(OVERLAY_BOX_MARGIN * p_font_size / OVERLAY_BOX_FONT_SIZE));
}

Size2 ScreenshotOverlayBox::get_max_text_size(const Size2i &p_image_size, int p_font_size) {
	const int margin = _get_overlay_margin(p_font_size);
	return Size2(p_image_size.x - 4 * margin, p_image_size.y * 2 / 3 - 2 * margin);
}

LocalVector<ScreenshotOverlayBox::Row> ScreenshotOverlayBox::make_rows(const Vector<String> &p_lines, const Ref<Font> &p_font, int p_font_size, bool p_one_line, const Size2 &p_max_size) {
	Vector<String> texts;
	if (p_one_line) {
		const int max_rows = int(p_max_size.y / p_font_size) + 1; // More than fit, because a row is higher than its letters.
		String text;
		for (const String &line : p_lines) {
			const String value = line.replace("\n", " ").strip_edges();
			if (value.is_empty()) {
				continue;
			}
			const String longer_text = text.is_empty() ? value : text + OVERLAY_BOX_SEPARATOR + value;
			if (!text.is_empty() && _shape_overlay_row(longer_text, p_font, p_font_size)->get_size().x > p_max_size.x) {
				texts.push_back(text);
				text = value;
				if (texts.size() > max_rows) {
					break;
				}
			} else {
				text = longer_text;
			}
		}
		if (!text.is_empty()) {
			texts.push_back(text);
		}
	} else {
		for (const String &line : p_lines) {
			texts.append_array(line.split("\n")); // A value of the game can have several lines.
		}
	}

	LocalVector<Row> rows;
	float height = 0.0;
	bool is_cut = false;
	const auto add_row = [&](const String &p_text, TextServer::Direction p_direction) {
		Row row;
		row.text = p_text;
		row.line = _shape_overlay_row(p_text, p_font, p_font_size, p_direction);
		const float row_height = row.line->get_size().y;
		is_cut = !rows.is_empty() && height + row_height > p_max_size.y;
		if (!is_cut) {
			height += row_height;
			rows.push_back(row);
		}
	};
	for (const String &text : texts) {
		if (text.is_empty()) {
			add_row(text, TextServer::DIRECTION_AUTO);
		} else {
			Ref<TextParagraph> paragraph;
			paragraph.instantiate();
			paragraph->set_break_flags(TextServer::BREAK_MANDATORY | TextServer::BREAK_WORD_BOUND | TextServer::BREAK_ADAPTIVE);
			paragraph->set_width(p_max_size.x);
			paragraph->add_string(text, p_font, p_font_size);
			// The direction of the whole line, because a row can begin with a word of another language.
			const TextServer::Direction direction = paragraph->get_inferred_direction();
			for (int i = 0; i < paragraph->get_line_count() && !is_cut; i++) {
				const Vector2i range = paragraph->get_line_range(i);
				add_row(text.substr(range.x, range.y - range.x).strip_edges(false, true), direction);
			}
		}
		if (is_cut) {
			break;
		}
	}

	if (is_cut) {
		Row &last_row = rows[rows.size() - 1];
		const TextServer::Direction direction = last_row.line->get_inferred_direction();
		String text = last_row.text;
		while (true) {
			last_row.text = text + OVERLAY_BOX_DOTS;
			last_row.line = _shape_overlay_row(last_row.text, p_font, p_font_size, direction);
			if (text.is_empty() || last_row.line->get_size().x <= p_max_size.x) {
				break;
			}
			text = text.substr(0, text.length() - 1).strip_edges(false, true);
		}
	}
	return rows;
}

void ScreenshotOverlayBox::draw(const Ref<Image> &p_image, const Vector<String> &p_lines, const Ref<Font> &p_font, float p_text_scale, bool p_one_line, Corner p_corner) {
	const Size2i image_size = p_image->get_size();
	const int font_size = get_font_size(image_size, p_text_scale);
	const int margin = _get_overlay_margin(font_size);
	const LocalVector<Row> rows = make_rows(p_lines, p_font, font_size, p_one_line, get_max_text_size(image_size, font_size));
	if (rows.is_empty()) {
		return;
	}

	Size2 text_size;
	for (const Row &row : rows) {
		const Size2 row_size = row.line->get_size();
		text_size.x = MAX(text_size.x, row_size.x);
		text_size.y += row_size.y;
	}
	const Size2i margins(2 * margin, 2 * margin);
	Rect2i rect;
	rect.size = (Size2i(text_size.ceil()) + margins).min(image_size - margins);
	const bool is_right = p_corner == CORNER_TOP_RIGHT || p_corner == CORNER_BOTTOM_RIGHT;
	const bool is_bottom = p_corner == CORNER_BOTTOM_LEFT || p_corner == CORNER_BOTTOM_RIGHT;
	rect.position.x = is_right ? image_size.x - margin - rect.size.x : margin;
	rect.position.y = is_bottom ? image_size.y - margin - rect.size.y : margin;

	// Only the pixels below the box are converted, so the rest of a picture with HDR colors keeps them.
	Ref<Image> box = p_image->get_region(rect);
	box->clear_mipmaps();
	box->convert(Image::FORMAT_RGBA8);
	uint8_t *pixels = box->ptrw();
	const uint8_t black[3] = { 0, 0, 0 };
	for (int i = 0; i < rect.size.x * rect.size.y; i++) {
		_blend_overlay_pixel(&pixels[i * 4], black, OVERLAY_BOX_ALPHA);
	}
	float y = margin;
	for (const Row &row : rows) {
		Vector2 position(margin, y + row.line->get_line_ascent());
		y += row.line->get_size().y;
		const RID shaped_text = row.line->get_rid();
		const Glyph *glyphs = TS->shaped_text_get_glyphs(shaped_text);
		const int64_t glyph_count = TS->shaped_text_get_glyph_count(shaped_text);
		for (int64_t i = 0; i < glyph_count; i++) {
			for (int j = 0; j < glyphs[i].repeat; j++) {
				_draw_overlay_glyph(pixels, rect.size, glyphs[i], position + Vector2(glyphs[i].x_off, glyphs[i].y_off));
				position.x += glyphs[i].advance;
			}
		}
	}
	box->convert(p_image->get_format());
	p_image->blit_rect(box, Rect2i(Point2i(), rect.size), rect.position);
	if (p_image->has_mipmaps()) {
		p_image->generate_mipmaps();
	}
}
