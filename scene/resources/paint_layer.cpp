/**************************************************************************/
/*  paint_layer.cpp                                                       */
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

#include "paint_layer.h"

#include "core/object/class_db.h"
#include "core/templates/local_vector.h"
#include "scene/resources/paint_brush.h"

#include <cstring> // memcmp, memcpy

// Collects the smallest rectangle around all pixels that were changed.
struct ChangedRegion {
	int left = INT32_MAX;
	int top = INT32_MAX;
	int right = -1;
	int bottom = -1;

	void add(int p_x, int p_y) {
		left = MIN(left, p_x);
		top = MIN(top, p_y);
		right = MAX(right, p_x);
		bottom = MAX(bottom, p_y);
	}

	Rect2i get_rect() const {
		return right < 0 ? Rect2i() : Rect2i(left, top, right - left + 1, bottom - top + 1);
	}
};

// The edges of a rectangle after a negative size is turned around. 64 bits, so that no sum overflows.
struct RectEdges {
	int64_t left = 0;
	int64_t top = 0;
	int64_t right = 0; // Exclusive.
	int64_t bottom = 0; // Exclusive.

	bool has_area() const { return right > left && bottom > top; }

	RectEdges(const Rect2i &p_rect) {
		const int64_t end_x = int64_t(p_rect.position.x) + p_rect.size.x;
		const int64_t end_y = int64_t(p_rect.position.y) + p_rect.size.y;
		left = MIN(int64_t(p_rect.position.x), end_x);
		top = MIN(int64_t(p_rect.position.y), end_y);
		right = MAX(int64_t(p_rect.position.x), end_x);
		bottom = MAX(int64_t(p_rect.position.y), end_y);
	}
};

static Ref<Image> _copy_image(const Ref<Image> &p_image) {
	// The pixels are shared until one of the two images is written to.
	return Image::create_from_data(p_image->get_width(), p_image->get_height(), p_image->has_mipmaps(), p_image->get_format(), p_image->get_data());
}

// How much one dab covers each pixel, from 0 to 255.
struct DabMask {
	int width = 0;
	int height = 0;
	LocalVector<uint8_t> coverage;
};

static bool _is_color_finite(const Color &p_color) {
	return Math::is_finite(p_color.r) && Math::is_finite(p_color.g) && Math::is_finite(p_color.b) && Math::is_finite(p_color.a);
}

// Lays a color over one RGBA8 pixel. Returns whether the pixel changed.
static bool _blend_pixel(uint8_t *r_pixel, const Color &p_color) {
	if (p_color.a <= 0.0f) {
		return false;
	}
	const Color mixed = Color::from_rgba8(r_pixel[0], r_pixel[1], r_pixel[2], r_pixel[3]).blend(p_color);
	const uint8_t bytes[4] = { uint8_t(mixed.get_r8()), uint8_t(mixed.get_g8()), uint8_t(mixed.get_b8()), uint8_t(mixed.get_a8()) };
	if ((bytes[3] == 0 && r_pixel[3] == 0) || memcmp(bytes, r_pixel, 4) == 0) {
		return false;
	}
	memcpy(r_pixel, bytes, 4);
	return true;
}

// Takes away transparency only, the color stays. Returns whether the pixel changed.
static bool _erase_pixel(uint8_t *r_pixel, float p_strength) {
	const uint8_t alpha = uint8_t(Math::round(r_pixel[3] * (1.0f - p_strength)));
	if (alpha == r_pixel[3]) {
		return false;
	}
	r_pixel[3] = alpha;
	return true;
}

// Full up to hardness x radius, then straight down to 0 at the radius.
static void _make_round_mask(int p_size, float p_hardness, DabMask &r_mask) {
	r_mask.width = p_size;
	r_mask.height = p_size;
	r_mask.coverage.resize_initialized(p_size * p_size);
	const float radius = p_size * 0.5f;
	const float full_radius = radius * p_hardness;
	for (int y = 0; y < p_size; y++) {
		for (int x = 0; x < p_size; x++) {
			const float distance = Vector2(x + 0.5f - radius, y + 0.5f - radius).length();
			float coverage = 0.0f;
			if (distance <= full_radius) {
				coverage = 1.0f;
			} else if (distance < radius) {
				coverage = (radius - distance) / (radius - full_radius);
			}
			r_mask.coverage[y * p_size + x] = uint8_t(Math::round(coverage * 255.0f));
		}
	}
}

// The transparency of the tip, scaled so that its longer side is as long as the brush is wide.
static bool _make_tip_mask(const Ref<Texture2D> &p_tip, int p_size, DabMask &r_mask) {
	const Ref<Image> pixels = p_tip->get_image();
	if (pixels.is_null() || pixels->is_empty()) {
		return false;
	}
	Ref<Image> shape = _copy_image(pixels);
	if (shape.is_null() || shape->is_empty() || (shape->is_compressed() && shape->decompress() != OK)) {
		return false;
	}
	shape->clear_mipmaps();
	shape->convert(Image::FORMAT_RGBA8);

	const int longer_side = MAX(shape->get_width(), shape->get_height());
	r_mask.width = MAX(1, int(Math::round(double(shape->get_width()) * p_size / longer_side)));
	r_mask.height = MAX(1, int(Math::round(double(shape->get_height()) * p_size / longer_side)));
	if (p_size < longer_side) {
		// Without mipmaps, a much smaller brush would skip pixels of the tip.
		shape->generate_mipmaps();
		shape->resize(r_mask.width, r_mask.height, Image::INTERPOLATE_TRILINEAR);
	} else if (p_size > longer_side) {
		shape->resize(r_mask.width, r_mask.height, Image::INTERPOLATE_BILINEAR);
	}

	const int count = r_mask.width * r_mask.height;
	const uint8_t *source = shape->ptr();
	r_mask.coverage.resize_initialized(count);
	for (int i = 0; i < count; i++) {
		r_mask.coverage[i] = source[i * 4 + 3];
	}
	return true;
}

// Collects the dabs of one stroke. Where dabs overlap, the strongest counts, so the stroke is one coat.
class StrokeCoverage {
	const DabMask &mask;
	Point2i last_origin;
	bool has_last_origin = false;
	double step = 1.0; // Between two dabs.
	double next = 0.0; // From the last point to the next dab.
	double last_x = 0.0;
	double last_y = 0.0;

	// The first pixel of a dab around a position. Whole pixels, so that size 1 always hits exactly one.
	static double _get_origin(double p_position, int p_length) {
		return Math::floor(p_position - (p_length - 1) * 0.5);
	}

	// Cuts the part from r_from to r_to of a line down to where it is between two limits.
	static bool _clip(double p_start, double p_delta, double p_min, double p_max, double &r_from, double &r_to) {
		if (p_delta == 0.0) {
			return p_start >= p_min && p_start <= p_max;
		}
		const double a = (p_min - p_start) / p_delta;
		const double b = (p_max - p_start) / p_delta;
		r_from = MAX(r_from, MIN(a, b));
		r_to = MIN(r_to, MAX(a, b));
		return r_from <= r_to;
	}

	void _add_dab(double p_x, double p_y) {
		const double origin_x = _get_origin(p_x, mask.width);
		const double origin_y = _get_origin(p_y, mask.height);
		if (origin_x + mask.width <= area.position.x || origin_y + mask.height <= area.position.y || origin_x >= area.get_end().x || origin_y >= area.get_end().y) {
			return;
		}
		const Point2i origin = Point2i(int(origin_x), int(origin_y));
		if (has_last_origin && origin == last_origin) {
			return;
		}
		last_origin = origin;
		has_last_origin = true;

		const Rect2i covered = Rect2i(origin, Size2i(mask.width, mask.height)).intersection(area);
		new_region = new_region.has_area() ? new_region.merge(covered) : covered;
		for (int y = covered.position.y; y < covered.get_end().y; y++) {
			const uint8_t *source = mask.coverage.ptr() + (y - origin.y) * mask.width + (covered.position.x - origin.x);
			uint8_t *target = coverage.ptr() + int64_t(y - area.position.y) * area.size.x + (covered.position.x - area.position.x);
			for (int x = 0; x < covered.size.x; x++) {
				target[x] = MAX(target[x], source[x]);
			}
		}
	}

public:
	Rect2i area; // The part of the picture that the stroke can touch.
	LocalVector<uint8_t> coverage; // One value per pixel of the area.
	Rect2i new_region; // Around the dabs since it was last emptied.

	void start(const Vector2 &p_point, double p_step) {
		step = p_step;
		next = p_step;
		last_x = p_point.x;
		last_y = p_point.y;
		_add_dab(last_x, last_y);
	}

	void add_point(const Vector2 &p_point) {
		// Rounding of the coordinates must not swallow a dab at the end of a line.
		constexpr double TOLERANCE = 0.001;

		const double start_x = last_x;
		const double start_y = last_y;
		const double delta_x = p_point.x - start_x;
		const double delta_y = p_point.y - start_y;
		const double length = Math::sqrt(delta_x * delta_x + delta_y * delta_y);
		if (length <= 0.0) {
			return;
		}
		last_x = p_point.x;
		last_y = p_point.y;

		const double min_x = area.position.x - mask.width;
		const double max_x = area.get_end().x + mask.width;
		const double min_y = area.position.y - mask.height;
		const double max_y = area.get_end().y + mask.height;
		// Only the part near the picture is walked, so a point far outside costs nothing.
		double from = 0.0;
		double to = 1.0;
		if (_clip(start_x, delta_x, min_x, max_x, from, to) && _clip(start_y, delta_y, min_y, max_y, from, to)) {
			const double from_x = CLAMP(start_x + delta_x * from, min_x, max_x);
			const double from_y = CLAMP(start_y + delta_y * from, min_y, max_y);
			const double part_x = CLAMP(start_x + delta_x * to, min_x, max_x) - from_x;
			const double part_y = CLAMP(start_y + delta_y * to, min_y, max_y) - from_y;
			const double part_length = Math::sqrt(part_x * part_x + part_y * part_y);
			double distance = next - from * length;
			if (distance < 0.0) {
				distance = step - Math::fmod(-distance, step);
			}
			for (; distance <= part_length + TOLERANCE; distance += step) {
				const double weight = part_length > 0.0 ? MIN(distance / part_length, 1.0) : 0.0;
				_add_dab(from_x + part_x * weight, from_y + part_y * weight);
			}
		}
		next = next > length ? next - length : step - Math::fmod(length - next, step);
	}

	// A dotted line keeps its distances, every other line reaches its last point.
	void finish() {
		if (step <= MAX(mask.width, mask.height)) {
			_add_dab(last_x, last_y);
		}
	}

	// For a stroke that is still growing, so it can reach every pixel.
	StrokeCoverage(const DabMask &p_mask, const Size2i &p_picture_size) :
			mask(p_mask), area(Point2i(), p_picture_size) {
		coverage.resize_initialized(uint32_t(area.size.x) * uint32_t(area.size.y));
	}

	StrokeCoverage(const DabMask &p_mask, const LocalVector<Vector2> &p_points, const Size2i &p_picture_size) :
			mask(p_mask) {
		double min_x = p_points[0].x;
		double max_x = min_x;
		double min_y = p_points[0].y;
		double max_y = min_y;
		for (const Vector2 &point : p_points) {
			min_x = MIN(min_x, double(point.x));
			max_x = MAX(max_x, double(point.x));
			min_y = MIN(min_y, double(point.y));
			max_y = MAX(max_y, double(point.y));
		}
		// Cut off before the conversion, as an integer cannot hold every coordinate.
		const int left = int(CLAMP(_get_origin(min_x, mask.width), 0.0, double(p_picture_size.x)));
		const int top = int(CLAMP(_get_origin(min_y, mask.height), 0.0, double(p_picture_size.y)));
		const int right = int(CLAMP(_get_origin(max_x, mask.width) + mask.width, 0.0, double(p_picture_size.x)));
		const int bottom = int(CLAMP(_get_origin(max_y, mask.height) + mask.height, 0.0, double(p_picture_size.y)));
		area = Rect2i(left, top, right - left, bottom - top);
		if (area.has_area()) {
			coverage.resize_initialized(uint32_t(area.size.x) * uint32_t(area.size.y));
		}
	}
};

// The shape of the brush. Returns false if the pixels of its tip cannot be read.
static bool _make_brush_mask(const Ref<PaintBrush> &p_brush, DabMask &r_mask) {
	if (p_brush->get_tip().is_valid()) {
		return _make_tip_mask(p_brush->get_tip(), p_brush->get_size(), r_mask);
	}
	_make_round_mask(p_brush->get_size(), p_brush->get_hardness(), r_mask);
	return true;
}

// The smallest rectangle with all pixels that differ, empty if none does.
Rect2i PaintLayer::_find_changed_region(const Ref<Image> &p_new_image) const {
	const int width = p_new_image->get_width();
	const int height = p_new_image->get_height();
	if (image.is_null()) {
		return Rect2i(0, 0, width, height);
	}

	const uint32_t *old_pixels = reinterpret_cast<const uint32_t *>(image->ptr());
	const uint32_t *new_pixels = reinterpret_cast<const uint32_t *>(p_new_image->ptr());
	if (old_pixels == new_pixels) {
		return Rect2i();
	}

	int left = width;
	int right = -1;
	int top = height;
	int bottom = -1;
	for (int y = 0; y < height; y++) {
		const uint32_t *old_row = old_pixels + int64_t(y) * width;
		const uint32_t *new_row = new_pixels + int64_t(y) * width;
		if (memcmp(old_row, new_row, width * sizeof(uint32_t)) == 0) {
			continue;
		}
		top = MIN(top, y);
		bottom = y;
		int first = 0;
		while (old_row[first] == new_row[first]) {
			first++;
		}
		int last = width - 1;
		while (old_row[last] == new_row[last]) {
			last--;
		}
		left = MIN(left, first);
		right = MAX(right, last);
	}
	if (bottom < 0) {
		return Rect2i();
	}
	return Rect2i(left, top, right - left + 1, bottom - top + 1);
}

void PaintLayer::reset_state() {
	Resource::reset_state();
	// A file holds only what is not the default. Quiet, because the new values follow at once.
	image.unref();
	visible = true;
	opacity = 1.0f;
}

void PaintLayer::set_image(const Ref<Image> &p_image) {
	if (p_image.is_null() && image.is_null()) {
		return; // The default value, for example when an empty layer is duplicated.
	}
	ERR_FAIL_COND_MSG(p_image.is_null() || p_image->is_empty(), "The image of a layer must not be empty.");
	ERR_FAIL_COND_MSG(image.is_valid() && image->get_size() != p_image->get_size(), vformat("The image of this layer must have the size %s, got %s.", image->get_size(), p_image->get_size()));

	Ref<Image> new_image = _copy_image(p_image);
	ERR_FAIL_COND_MSG(new_image.is_null() || new_image->is_empty(), "The image of a layer could not be copied.");
	if (new_image->is_compressed()) {
		ERR_FAIL_COND_MSG(new_image->decompress() != OK || new_image->is_compressed(), "The compressed image of a layer could not be unpacked.");
	}
	new_image->clear_mipmaps();
	new_image->convert(Image::FORMAT_RGBA8);

	const Rect2i region = _find_changed_region(new_image);
	if (!region.has_area()) {
		return;
	}
	image = new_image;
	_emit_region_changed(region);
}

Ref<Image> PaintLayer::get_image() const {
	if (image.is_null()) {
		return Ref<Image>();
	}
	return _copy_image(image);
}

void PaintLayer::set_opacity(float p_opacity) {
	// Written so that NAN fails the comparison.
	ERR_FAIL_COND_MSG(!(p_opacity >= 0.0f && p_opacity <= 1.0f), vformat("The opacity of a layer must be from 0 to 1, got %f.", p_opacity));
	if (opacity == p_opacity) {
		return;
	}
	opacity = p_opacity;
	emit_changed();
}

void PaintLayer::set_visible(bool p_visible) {
	if (visible == p_visible) {
		return;
	}
	visible = p_visible;
	emit_changed();
}

void PaintLayer::_paint_stroke(const PackedVector2Array &p_points, const Color &p_color, const Ref<PaintBrush> &p_brush, bool p_erase) {
	ERR_FAIL_COND_MSG(p_brush.is_null(), "A stroke needs a brush.");
	ERR_FAIL_COND_MSG(image.is_null(), "The layer has no image to paint on.");
	ERR_FAIL_COND_MSG(!_is_color_finite(p_color), "The color of a stroke must be made of finite numbers.");

	LocalVector<Vector2> points;
	points.reserve(p_points.size());
	for (const Vector2 &point : p_points) {
		if (point.is_finite()) {
			points.push_back(point);
		}
	}
	const int skipped = p_points.size() - int(points.size());
	if (skipped > 0) {
		ERR_PRINT(vformat("%d points of a stroke were skipped, because they are not finite numbers.", skipped));
	}
	if (points.is_empty()) {
		return;
	}

	DabMask mask;
	ERR_FAIL_COND_MSG(!_make_brush_mask(p_brush, mask), "The pixels of the brush tip could not be read.");

	// First the whole stroke, then one mix with the layer.
	StrokeCoverage stroke(mask, points, image->get_size());
	if (!stroke.area.has_area()) {
		return;
	}
	stroke.start(points[0], double(p_brush->get_spacing()) * p_brush->get_size());
	for (uint32_t i = 1; i < points.size(); i++) {
		stroke.add_point(points[i]);
	}
	stroke.finish();

	Color color = p_color.clamp();
	const float strength = (p_erase ? 1.0f : color.a) * p_brush->get_opacity();
	const int width = image->get_width();
	const Rect2i &area = stroke.area;
	const uint8_t *coverage = stroke.coverage.ptr();
	uint8_t *pixels = image->ptrw();
	ChangedRegion region;
	for (int y = area.position.y; y < area.get_end().y; y++) {
		for (int x = area.position.x; x < area.get_end().x; x++, coverage++) {
			if (*coverage == 0) {
				continue;
			}
			uint8_t *pixel = pixels + (int64_t(y) * width + x) * 4;
			color.a = strength * (*coverage / 255.0f);
			if (p_erase ? _erase_pixel(pixel, color.a) : _blend_pixel(pixel, color)) {
				region.add(x, y);
			}
		}
	}
	_emit_region_changed(region.get_rect());
}

void PaintLayer::_emit_region_changed(const Rect2i &p_region) {
	if (p_region.has_area()) {
		emit_signal(SNAME("region_changed"), p_region);
	}
}

void PaintLayer::restore_region(const Ref<Image> &p_image, const Rect2i &p_region) {
	ERR_FAIL_COND(image.is_null() || p_image.is_null() || p_image->get_size() != image->get_size() || p_image->get_format() != image->get_format());
	const Rect2i region = p_region.intersection(Rect2i(Point2i(), image->get_size()));
	if (!region.has_area()) {
		return;
	}
	const int width = image->get_width();
	const uint8_t *source = p_image->ptr();
	uint8_t *target = image->ptrw();
	for (int y = region.position.y; y < region.get_end().y; y++) {
		const int64_t first_byte = (int64_t(y) * width + region.position.x) * 4;
		memcpy(target + first_byte, source + first_byte, int64_t(region.size.x) * 4);
	}
	_emit_region_changed(region);
}

// Mixes again only where new dabs are, always with the pixels from before the stroke. So it stays one coat.
void PaintStroke::_mix_new_dabs() {
	const Rect2i region = coverage->new_region;
	coverage->new_region = Rect2i();
	if (!region.has_area() || layer->image.is_null() || layer->image->get_size() != image_before->get_size()) {
		return;
	}
	const int width = image_before->get_width();
	const uint8_t *pixels_before = image_before->ptr();
	uint8_t *pixels = layer->image->ptrw();
	Color mixed_color = color;
	for (int y = region.position.y; y < region.get_end().y; y++) {
		int64_t index = int64_t(y) * width + region.position.x;
		for (int x = 0; x < region.size.x; x++, index++) {
			const uint8_t pixel_coverage = coverage->coverage[index];
			if (pixel_coverage == 0) {
				continue;
			}
			uint8_t *pixel = pixels + index * 4;
			memcpy(pixel, pixels_before + index * 4, 4);
			mixed_color.a = strength * (pixel_coverage / 255.0f);
			if (erase) {
				_erase_pixel(pixel, mixed_color.a);
			} else {
				_blend_pixel(pixel, mixed_color);
			}
		}
	}
	layer->_emit_region_changed(region);
}

bool PaintStroke::start(const Ref<PaintLayer> &p_layer, const Vector2 &p_point, const Color &p_color, const Ref<PaintBrush> &p_brush, bool p_erase) {
	ERR_FAIL_COND_V(p_layer.is_null() || p_layer->image.is_null() || p_brush.is_null() || !p_point.is_finite(), false);
	ERR_FAIL_COND_V_MSG(!_is_color_finite(p_color), false, "The color of a stroke must be made of finite numbers.");
	mask = memnew(DabMask);
	ERR_FAIL_COND_V_MSG(!_make_brush_mask(p_brush, *mask), false, "The pixels of the brush tip could not be read.");

	layer = p_layer;
	image_before = p_layer->get_image();
	color = p_color.clamp();
	erase = p_erase;
	strength = (p_erase ? 1.0f : color.a) * p_brush->get_opacity();
	coverage = memnew(StrokeCoverage(*mask, image_before->get_size()));
	coverage->start(p_point, double(p_brush->get_spacing()) * p_brush->get_size());
	_mix_new_dabs();
	return true;
}

void PaintStroke::add_point(const Vector2 &p_point) {
	ERR_FAIL_COND(!coverage || !p_point.is_finite());
	coverage->add_point(p_point);
	_mix_new_dabs();
}

void PaintStroke::finish() {
	ERR_FAIL_NULL(coverage);
	coverage->finish();
	_mix_new_dabs();
}

PaintStroke::~PaintStroke() {
	if (coverage) {
		memdelete(coverage);
	}
	if (mask) {
		memdelete(mask);
	}
}

void PaintLayer::draw_stroke(const PackedVector2Array &p_points, const Color &p_color, const Ref<PaintBrush> &p_brush) {
	_paint_stroke(p_points, p_color, p_brush, false);
}

void PaintLayer::erase_stroke(const PackedVector2Array &p_points, const Ref<PaintBrush> &p_brush) {
	_paint_stroke(p_points, Color(), p_brush, true);
}

// Where the middle of the brush runs along an outline. An odd brush is centered on the outermost pixels,
// an even one on the edge between two pixels. So the outline is the same on all sides.
static double _get_outline_inset(const Ref<PaintBrush> &p_brush) {
	return p_brush->get_size() % 2 == 1 ? 0.5 : 0.0;
}

void PaintLayer::draw_rectangle(const Rect2i &p_rect, const Color &p_color, const Ref<PaintBrush> &p_brush) {
	ERR_FAIL_COND_MSG(p_brush.is_null(), "The outline of a rectangle needs a brush.");
	const RectEdges edges(p_rect);
	if (!edges.has_area()) {
		return;
	}
	const double inset = _get_outline_inset(p_brush);
	const Vector2 top_left = Vector2(edges.left + inset, edges.top + inset);
	const Vector2 bottom_right = Vector2(edges.right - inset, edges.bottom - inset);

	PackedVector2Array points;
	points.push_back(top_left);
	points.push_back(Vector2(bottom_right.x, top_left.y));
	points.push_back(bottom_right);
	points.push_back(Vector2(top_left.x, bottom_right.y));
	points.push_back(top_left);
	_paint_stroke(points, p_color, p_brush, false);
}

void PaintLayer::draw_ellipse(const Rect2i &p_rect, const Color &p_color, const Ref<PaintBrush> &p_brush) {
	ERR_FAIL_COND_MSG(p_brush.is_null(), "The outline of an ellipse needs a brush.");
	const RectEdges edges(p_rect);
	if (!edges.has_area()) {
		return;
	}
	const double inset = _get_outline_inset(p_brush);
	const double center_x = (edges.left + edges.right) * 0.5;
	const double center_y = (edges.top + edges.bottom) * 0.5;
	const double radius_x = (edges.right - edges.left) * 0.5 - inset;
	const double radius_y = (edges.bottom - edges.top) * 0.5 - inset;

	// Enough lines to stay within about 1/8 pixel of the curve. A multiple of 4 reaches all four sides of the rectangle.
	const int quarter = int(CLAMP(Math::ceil(Math::TAU * 0.25 * Math::sqrt(MAX(radius_x, radius_y))), 2.0, 1024.0));
	const int count = quarter * 4;
	PackedVector2Array points;
	points.resize(count + 1);
	Vector2 *write = points.ptrw();
	for (int i = 0; i <= count; i++) {
		const double angle = Math::TAU * (i % count) / count;
		write[i] = Vector2(center_x + Math::cos(angle) * radius_x, center_y + Math::sin(angle) * radius_y);
	}
	_paint_stroke(points, p_color, p_brush, false);
}

void PaintLayer::fill_rectangle(const Rect2i &p_rect, const Color &p_color) {
	ERR_FAIL_COND_MSG(image.is_null(), "The layer has no image to paint on.");
	ERR_FAIL_COND_MSG(!_is_color_finite(p_color), "The color of a rectangle must be made of finite numbers.");

	const RectEdges edges(p_rect);
	const int width = image->get_width();
	const int left = int(CLAMP(edges.left, int64_t(0), int64_t(width)));
	const int right = int(CLAMP(edges.right, int64_t(0), int64_t(width)));
	const int top = int(CLAMP(edges.top, int64_t(0), int64_t(image->get_height())));
	const int bottom = int(CLAMP(edges.bottom, int64_t(0), int64_t(image->get_height())));
	if (left >= right || top >= bottom) {
		return;
	}

	const Color color = p_color.clamp();
	uint8_t *pixels = image->ptrw();
	ChangedRegion region;
	for (int y = top; y < bottom; y++) {
		uint8_t *row = pixels + int64_t(y) * width * 4;
		for (int x = left; x < right; x++) {
			if (_blend_pixel(row + x * 4, color)) {
				region.add(x, y);
			}
		}
	}
	_emit_region_changed(region.get_rect());
}

void PaintLayer::fill_ellipse(const Rect2i &p_rect, const Color &p_color) {
	ERR_FAIL_COND_MSG(image.is_null(), "The layer has no image to paint on.");
	ERR_FAIL_COND_MSG(!_is_color_finite(p_color), "The color of an ellipse must be made of finite numbers.");

	const RectEdges edges(p_rect);
	const int width = image->get_width();
	const int top = int(CLAMP(edges.top, int64_t(0), int64_t(image->get_height())));
	const int bottom = int(CLAMP(edges.bottom, int64_t(0), int64_t(image->get_height())));
	if (!edges.has_area() || top >= bottom || edges.left >= width || edges.right <= 0) {
		return;
	}

	const double center_x = (edges.left + edges.right) * 0.5;
	const double center_y = (edges.top + edges.bottom) * 0.5;
	const double radius_x = (edges.right - edges.left) * 0.5;
	const double radius_y = (edges.bottom - edges.top) * 0.5;
	const Color color = p_color.clamp();
	uint8_t *pixels = image->ptrw();
	ChangedRegion region;
	for (int y = top; y < bottom; y++) {
		// A pixel belongs to the ellipse if its middle is inside.
		const double height_part = (y + 0.5 - center_y) / radius_y;
		const double half_width = radius_x * Math::sqrt(MAX(0.0, 1.0 - height_part * height_part));
		const int first = int(CLAMP(Math::ceil(center_x - half_width - 0.5), 0.0, double(width)));
		const int last = int(CLAMP(Math::floor(center_x + half_width - 0.5), -1.0, double(width - 1)));
		uint8_t *row = pixels + int64_t(y) * width * 4;
		for (int x = first; x <= last; x++) {
			if (_blend_pixel(row + x * 4, color)) {
				region.add(x, y);
			}
		}
	}
	_emit_region_changed(region.get_rect());
}

void PaintLayer::fill_area(const Vector2i &p_position, const Color &p_color, float p_tolerance) {
	ERR_FAIL_COND_MSG(image.is_null(), "The layer has no image to paint on.");
	const int width = image->get_width();
	const int height = image->get_height();
	ERR_FAIL_COND_MSG(p_position.x < 0 || p_position.y < 0 || p_position.x >= width || p_position.y >= height, vformat("The position %s is outside the layer of the size %s.", p_position, image->get_size()));
	// Written so that NAN fails the comparison.
	ERR_FAIL_COND_MSG(!(p_tolerance >= 0.0f && p_tolerance <= 1.0f), vformat("The tolerance of a fill must be from 0 to 1, got %f.", p_tolerance));
	ERR_FAIL_COND_MSG(!_is_color_finite(p_color), "The color of a fill must be made of finite numbers.");

	const uint8_t new_bytes[4] = { uint8_t(p_color.get_r8()), uint8_t(p_color.get_g8()), uint8_t(p_color.get_b8()), uint8_t(p_color.get_a8()) };
	// The small addition keeps a tolerance such as 51 / 255 from ending just below the whole number.
	const int max_difference = int(Math::floor(p_tolerance * 255.0 + 0.001));
	uint8_t *pixels = image->ptrw();
	uint8_t start_bytes[4];
	memcpy(start_bytes, pixels + (int64_t(p_position.y) * width + p_position.x) * 4, 4);

	// Needed because the new color can be similar to the old one.
	LocalVector<uint8_t> visited;
	visited.resize_initialized(uint32_t(width) * uint32_t(height));

	const auto is_open = [&](int p_x, int p_y) {
		const uint32_t index = uint32_t(p_y) * uint32_t(width) + uint32_t(p_x);
		if (visited[index]) {
			return false;
		}
		const uint8_t *pixel = pixels + int64_t(index) * 4;
		for (int i = 0; i < 4; i++) {
			if (Math::abs(int(pixel[i]) - int(start_bytes[i])) > max_difference) {
				return false;
			}
		}
		return true;
	};

	// Whole rows at once: each entry is one pixel of a row that is still open.
	ChangedRegion region;
	LocalVector<Point2i> open;
	open.push_back(p_position);
	while (!open.is_empty()) {
		const Point2i start = open[open.size() - 1];
		open.resize(open.size() - 1);
		if (!is_open(start.x, start.y)) {
			continue;
		}
		int left = start.x;
		while (left > 0 && is_open(left - 1, start.y)) {
			left--;
		}
		int right = start.x;
		while (right < width - 1 && is_open(right + 1, start.y)) {
			right++;
		}
		for (int x = left; x <= right; x++) {
			const uint32_t index = uint32_t(start.y) * uint32_t(width) + uint32_t(x);
			visited[index] = 1;
			uint8_t *pixel = pixels + int64_t(index) * 4;
			if (memcmp(pixel, new_bytes, 4) != 0) {
				memcpy(pixel, new_bytes, 4);
				region.add(x, start.y);
			}
		}
		for (int y = start.y - 1; y <= start.y + 1; y += 2) {
			if (y < 0 || y >= height) {
				continue;
			}
			bool in_run = false;
			for (int x = left; x <= right; x++) {
				const bool is_pixel_open = is_open(x, y);
				if (is_pixel_open && !in_run) {
					open.push_back(Point2i(x, y));
				}
				in_run = is_pixel_open;
			}
		}
	}
	_emit_region_changed(region.get_rect());
}

void PaintLayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_image", "value"), &PaintLayer::set_image);
	ClassDB::bind_method(D_METHOD("get_image"), &PaintLayer::get_image);
	ClassDB::bind_method(D_METHOD("set_opacity", "value"), &PaintLayer::set_opacity);
	ClassDB::bind_method(D_METHOD("get_opacity"), &PaintLayer::get_opacity);
	ClassDB::bind_method(D_METHOD("set_visible", "value"), &PaintLayer::set_visible);
	ClassDB::bind_method(D_METHOD("is_visible"), &PaintLayer::is_visible);

	ClassDB::bind_method(D_METHOD("draw_stroke", "points", "color", "brush"), &PaintLayer::draw_stroke);
	ClassDB::bind_method(D_METHOD("erase_stroke", "points", "brush"), &PaintLayer::erase_stroke);
	ClassDB::bind_method(D_METHOD("draw_rectangle", "rect", "color", "brush"), &PaintLayer::draw_rectangle);
	ClassDB::bind_method(D_METHOD("draw_ellipse", "rect", "color", "brush"), &PaintLayer::draw_ellipse);
	ClassDB::bind_method(D_METHOD("fill_rectangle", "rect", "color"), &PaintLayer::fill_rectangle);
	ClassDB::bind_method(D_METHOD("fill_ellipse", "rect", "color"), &PaintLayer::fill_ellipse);
	ClassDB::bind_method(D_METHOD("fill_area", "position", "color", "tolerance"), &PaintLayer::fill_area, DEFVAL(0.0f));

	// The getter returns a new copy each time, so savers must keep the first one they read.
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "image", PROPERTY_HINT_RESOURCE_TYPE, Image::get_class_static(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_RESOURCE_NOT_PERSISTENT), "set_image", "get_image");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "opacity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_opacity", "get_opacity");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "visible"), "set_visible", "is_visible");

	ADD_SIGNAL(MethodInfo("region_changed", PropertyInfo(Variant::RECT2I, "region")));
}
