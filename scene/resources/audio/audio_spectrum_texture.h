/**************************************************************************/
/*  audio_spectrum_texture.h                                              */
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

#include "core/os/mutex.h"
#include "core/templates/local_vector.h"
#include "scene/resources/texture.h"
#include "servers/audio/audio_tap.h"
#include "servers/audio/effects/audio_effect_spectrum_analyzer.h"

class AudioStreamPlayback;
class AudioStreamPlayerInternal;

// One pixel of an AudioSpectrumTexture, as it is uploaded: four half floats (`Image::FORMAT_RGBAH`).
struct AudioSpectrumPixel {
	uint16_t both = 0;
	uint16_t left = 0;
	uint16_t right = 0;
	uint16_t alpha = 0;
};

static_assert(sizeof(AudioSpectrumPixel) == 8);

// The sound that plays right now as a row of pixels: a spectrum or a waveform, for shaders.
// Saved: the settings only, never the picture.
class AudioSpectrumTexture : public Texture2D {
	GDCLASS(AudioSpectrumTexture, Texture2D);

	friend class TestAudioSpectrumTextureAccessor;

public:
	enum DataMode {
		MODE_SPECTRUM,
		MODE_WAVEFORM,
	};

	// What the picture shows, for the preview in the inspector. Not open to scripts.
	enum SourceState {
		SOURCE_LIVE,
		SOURCE_EXAMPLE, // Nothing plays. Only the editor shows the example, a game shows silence.
		SOURCE_UNKNOWN_BUS,
		SOURCE_WRONG_NODE,
	};

private:
	// C# deletes textures on another thread, and files can be loaded on one. The update holds this lock for all textures, not one
	// lock in each: the destructor waits for it, so no texture disappears while its picture is made. Nothing is printed and no
	// signal is emitted under it.
	static Mutex mutex;
	static LocalVector<AudioSpectrumTexture *> textures; // All that exist.

	StringName bus;
	NodePath player_path;
	ObjectID player_id; // Stays when the player is deleted: the bus is not shown instead.
	DataMode mode = MODE_SPECTRUM;
	AudioEffectSpectrumAnalyzer::FFTSize fft_size = AudioEffectSpectrumAnalyzer::FFT_SIZE_1024;
	int width = 64;
	float min_frequency = 20.0f;
	float max_frequency = 16000.0f;
	float min_db = -60.0f;
	float max_db = -6.0f;
	float rise_time = 0.05f;
	float fall_time = 0.3f;
	float waveform_length = 0.02f;

	LocalVector<AudioSpectrumPixel> levels; // The picture, `width` pixels.
	mutable RID texture;

	// The source. The mixer writes into the buffer, the main thread reads it, once per drawn frame.
	AudioTap tap; // Empty until the first drawn frame.
	float mix_rate = 0.0f;
	bool source_changed = true;
	bool player_from_code = false; // From `set_player()`, it wins over the path.
	bool wrong_node = false; // The path was followed and leads to no player.
	bool source_reported = false; // Every message comes once per setting.
	bool sample_reported = false;
	LocalVector<ObjectID> playbacks; // The playbacks of the player that the mixer knows.
	uint64_t source_start = 0; // Samples before this number belong to an earlier source.
	uint64_t last_written = 0;
	double time_without_samples = 0.0;
	LocalVector<AudioFrame> latest; // The newest samples, the last one is the newest.

	Ref<AudioEffectSpectrumAnalyzerInstance> analyzer; // On no bus.
	LocalVector<Vector2> bands; // Left and right after the smoothing. A half float is too coarse for slow falls.

	void _clear_levels();
	static void _update_frame();
	static void _update_pictures(const LocalVector<AudioSpectrumTexture *> &p_textures, double p_delta);
	void _update_picture(double p_delta, LocalVector<String> &r_warnings);
	void _update_tap(LocalVector<String> &r_warnings);
	void _update_playbacks();
	void _show_still_picture(bool p_example);
	void _read_latest(uint64_t p_written, uint32_t p_frames);
	void _copy_latest(uint64_t p_written);
	Vector2 _get_magnitude_at(float p_position) const;
	Vector2 _get_loudness(const Vector2 &p_magnitude) const;
	void _update_bands(uint64_t p_written, bool p_silent, double p_delta);
	bool _set_level(uint32_t p_index, float p_both, float p_left, float p_right);

	static AudioStreamPlayerInternal *_get_player_internal(Node *p_player);
	Vector<Ref<AudioStreamPlayback>> _get_playbacks() const;
	bool _is_bus_shown() const { return player_id.is_null() && player_path.is_empty(); }
	void _set_player_id(ObjectID p_player_id);
	void _find_player();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	virtual void reset_local_to_scene() override;

public:
	void set_bus(const StringName &p_bus);
	StringName get_bus() const;

	void set_player_path(const NodePath &p_path);
	NodePath get_player_path() const;

	void set_player(Node *p_player);
	Node *get_player() const;

	SourceState get_source_state() const;

	void set_mode(DataMode p_mode);
	DataMode get_mode() const;

	void set_width(int p_width);
	virtual int get_width() const override;

	void set_fft_size(AudioEffectSpectrumAnalyzer::FFTSize p_fft_size);
	AudioEffectSpectrumAnalyzer::FFTSize get_fft_size() const;

	void set_min_frequency(float p_frequency);
	float get_min_frequency() const;
	void set_max_frequency(float p_frequency);
	float get_max_frequency() const;

	void set_min_db(float p_db);
	float get_min_db() const;
	void set_max_db(float p_db);
	float get_max_db() const;

	void set_rise_time(float p_time);
	float get_rise_time() const;
	void set_fall_time(float p_time);
	float get_fall_time() const;

	void set_waveform_length(float p_length);
	float get_waveform_length() const;

	virtual int get_height() const override { return 1; }
	virtual bool has_alpha() const override { return false; }
	virtual RID get_rid() const override;
	virtual Ref<Image> get_image() const override;

	virtual void setup_local_to_scene() override;

	AudioSpectrumTexture();
	~AudioSpectrumTexture();
};

VARIANT_ENUM_CAST(AudioSpectrumTexture::DataMode);
