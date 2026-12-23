/**************************************************************************/
/*  audio_bus_slider.h                                                    */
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

#include "scene/gui/slider.h"

// The shared part of AudioBusHSlider and AudioBusVSlider (#755): one slider sets the volume of one audio bus.
// Empty bus_name = a plain slider with the range of the display mode (the editor mixer uses it that way).
class AudioBusSliderImpl {
public:
	enum DisplayMode {
		DISPLAY_LINEAR,
		DISPLAY_DECIBEL,
	};

	static constexpr double MIN_DECIBEL = -80.0;
	static constexpr double MAX_DECIBEL = 24.0;

private:
	Slider *slider = nullptr;
	Callable refresh_callable;
	StringName bus_name;
	DisplayMode display_mode = DISPLAY_LINEAR;
	bool store = true;
	bool mute_on_zero = false;
	bool zero_muted = false; // The bus was muted by this slider reaching zero.
	bool applying = false;
	bool connected = false;

	static bool _use_store(const StringName &p_bus_name, bool p_store, bool p_mute);
	static bool _is_mute_waiting(const StringName &p_bus_name, int p_bus);

public:
	void setup(Slider *p_slider, const Callable &p_refresh);
	void enter_tree();
	void exit_tree();
	void update_range();
	// Reads the volume of the bus into the slider, without a signal.
	void refresh();
	// The slider value changed by the user or by code: writes it to the bus.
	void apply(double p_value);

	void set_bus_name(const StringName &p_name);
	StringName get_bus_name() const { return bus_name; }
	void set_display_mode(DisplayMode p_mode);
	DisplayMode get_display_mode() const { return display_mode; }
	void set_store(bool p_store);
	bool is_store() const { return store; }
	void set_mute_on_zero(bool p_enabled);
	bool is_mute_on_zero() const { return mute_on_zero; }
	void toggle_mute();
	PackedStringArray get_warnings() const;

	// The mute of one bus, shared with AudioBusMuteButton (#953). The bus must exist.
	// Reads the choice that waits for SettingsServer::apply(), otherwise the state of the bus.
	static bool read_bus_mute(const StringName &p_bus_name, int p_bus, bool p_store);
	static void write_bus_mute(const StringName &p_bus_name, int p_bus, bool p_mute, bool p_store);

	// Mapping of the slider value (see DisplayMode) and decibel.
	static double value_to_db(DisplayMode p_mode, double p_value);
	static double db_to_value(DisplayMode p_mode, double p_db);
};

// An HSlider that sets the volume of one audio bus.
class AudioBusHSlider : public HSlider {
	GDCLASS(AudioBusHSlider, HSlider);

	AudioBusSliderImpl impl;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	enum DisplayMode {
		DISPLAY_LINEAR = AudioBusSliderImpl::DISPLAY_LINEAR,
		DISPLAY_DECIBEL = AudioBusSliderImpl::DISPLAY_DECIBEL,
	};

	void _refresh() { impl.refresh(); }
	void _apply_value(double p_value) { impl.apply(p_value); }
	PackedStringArray get_configuration_warnings() const override;

	void set_bus_name(const StringName &p_name) { impl.set_bus_name(p_name); }
	StringName get_bus_name() const { return impl.get_bus_name(); }
	void set_display_mode(DisplayMode p_mode) { impl.set_display_mode(AudioBusSliderImpl::DisplayMode(p_mode)); }
	DisplayMode get_display_mode() const { return DisplayMode(impl.get_display_mode()); }
	void set_store(bool p_store) { impl.set_store(p_store); }
	bool is_store() const { return impl.is_store(); }
	void set_mute_on_zero(bool p_enabled) { impl.set_mute_on_zero(p_enabled); }
	bool is_mute_on_zero() const { return impl.is_mute_on_zero(); }
	void toggle_mute() { impl.toggle_mute(); }

	AudioBusHSlider();
};

VARIANT_ENUM_CAST(AudioBusHSlider::DisplayMode);

// A VSlider that sets the volume of one audio bus.
class AudioBusVSlider : public VSlider {
	GDCLASS(AudioBusVSlider, VSlider);

	AudioBusSliderImpl impl;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	enum DisplayMode {
		DISPLAY_LINEAR = AudioBusSliderImpl::DISPLAY_LINEAR,
		DISPLAY_DECIBEL = AudioBusSliderImpl::DISPLAY_DECIBEL,
	};

	void _refresh() { impl.refresh(); }
	void _apply_value(double p_value) { impl.apply(p_value); }
	PackedStringArray get_configuration_warnings() const override;

	void set_bus_name(const StringName &p_name) { impl.set_bus_name(p_name); }
	StringName get_bus_name() const { return impl.get_bus_name(); }
	void set_display_mode(DisplayMode p_mode) { impl.set_display_mode(AudioBusSliderImpl::DisplayMode(p_mode)); }
	DisplayMode get_display_mode() const { return DisplayMode(impl.get_display_mode()); }
	void set_store(bool p_store) { impl.set_store(p_store); }
	bool is_store() const { return impl.is_store(); }
	void set_mute_on_zero(bool p_enabled) { impl.set_mute_on_zero(p_enabled); }
	bool is_mute_on_zero() const { return impl.is_mute_on_zero(); }
	void toggle_mute() { impl.toggle_mute(); }

	AudioBusVSlider();
};

VARIANT_ENUM_CAST(AudioBusVSlider::DisplayMode);
