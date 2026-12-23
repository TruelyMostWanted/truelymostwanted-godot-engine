/**************************************************************************/
/*  probe.cpp                                                             */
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

#include <godot_cpp/classes/time_span_picker.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/godot.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
using namespace godot;
#define CHECK_OK(c) UtilityFunctions::print((c) ? "PROBE PASS " : "PROBE FAIL ", #c)
static const Variant::Type TIME_SPAN = Variant::Type(GDEXTENSION_VARIANT_TYPE_TIME_SPAN);

class Probe : public Object {
	GDCLASS(Probe, Object)
protected:
	static void _bind_methods() {
		ClassDB::bind_static_method("Probe", D_METHOD("run"), &Probe::run);
		ClassDB::bind_static_method("Probe", D_METHOD("twice", "span"), &Probe::twice);
	}

public:
	static Variant twice(const Variant &p_span) {
		Variant r;
		bool valid = false;
		Variant::evaluate(Variant::OP_ADD, p_span, p_span, r, valid);
		return r;
	}
	static void run();
};
void Probe::run() {
	Variant a = Variant::call_static(TIME_SPAN, "from_minutes", 90.0);
	CHECK_OK(a.get_type() == TIME_SPAN);
	CHECK_OK(double(a.get("total_minutes")) == 90.0);
	Variant b = a;
	CHECK_OK(b == a);
	b.call("add_hours", 1.0);
	CHECK_OK(double(b.get("total_minutes")) == 150.0);
	CHECK_OK(double(a.get("total_minutes")) == 90.0);
	CHECK_OK(a < b);
	b.set("days", 2);
	CHECK_OK(int64_t(b.get("days")) == 2);
	Variant sum;
	bool valid = false;
	Variant::evaluate(Variant::OP_ADD, a, a, sum, valid);
	CHECK_OK(valid && double(sum.get("total_minutes")) == 180.0);
	CHECK_OK(!String(a.call("to_text")).is_empty());
	TimeSpanPicker *p = memnew(TimeSpanPicker);
	p->set("value", a);
	CHECK_OK(p->get("value") == a);
	CHECK_OK(p->call("get_value") == a);
	memdelete(p);
	for (int i = 0; i < 1000; i++) {
		b = a;
		b = Variant();
	}
	CHECK_OK(b.get_type() == Variant::NIL);
#ifdef PROBE_DATE_TIME
	Variant date = Variant::call_static(Variant::Type(GDEXTENSION_VARIANT_TYPE_DATE_TIME), "now");
	Variant later = date;
	later.call("add_days", 1);
	CHECK_OK(date.get_type() == Variant::Type(GDEXTENSION_VARIANT_TYPE_DATE_TIME));
	CHECK_OK(int64_t(date.get("year")) >= 2026);
	CHECK_OK(date < later);
	CHECK_OK(!String(later.call("to_text")).is_empty());
#endif
}
static void init(ModuleInitializationLevel l) {
	if (l == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(Probe);
	}
}
static void deinit(ModuleInitializationLevel) {}
extern "C" GDExtensionBool GDE_EXPORT probe_init(GDExtensionInterfaceGetProcAddress g, GDExtensionClassLibraryPtr l, GDExtensionInitialization *i) {
	GDExtensionBinding::InitObject o(g, l, i);
	o.register_initializer(init);
	o.register_terminator(deinit);
	o.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
	return o.init();
}
