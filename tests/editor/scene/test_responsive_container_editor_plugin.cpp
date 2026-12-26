/**************************************************************************/
/*  test_responsive_container_editor_plugin.cpp                           */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_responsive_container_editor_plugin)

#ifdef TOOLS_ENABLED

#include "editor/scene/gui/responsive_container_editor_plugin.h"
#include "scene/gui/box_container.h"
#include "scene/gui/responsive_container.h"
#include "scene/gui/tab_container.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestResponsiveContainerEditorPlugin {

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-19: The layout preview stays inside a narrow dock") {
	ResponsiveContainer *container = memnew(ResponsiveContainer);
	for (int i = 0; i < 4; i++) {
		Control *child = memnew(Control);
		child->set_custom_minimum_size(Size2(100, 40));
		container->add_child(child);
	}
	SceneTree::get_singleton()->get_root()->add_child(container);

	// As in the editor: the page of a dock is the child of a TabContainer.
	TabContainer *dock = memnew(TabContainer);
	VBoxContainer *page = memnew(VBoxContainer);
	dock->add_child(page);
	SceneTree::get_singleton()->get_root()->add_child(dock);
	dock->set_size(Size2(280, 600));
	SceneTree::get_singleton()->process(0);
	const Rect2 rect = page->get_rect();
	REQUIRE(rect.size.width <= 280);

	ResponsiveLayoutsPreview *preview = memnew(ResponsiveLayoutsPreview);
	preview->edit(container);
	page->add_child(preview);
	SceneTree::get_singleton()->process(0);
	SceneTree::get_singleton()->process(0);

	CHECK(preview->get_combined_minimum_size().height > 40); // The card is built.
	CHECK(page->get_rect() == rect);
	CHECK(preview->get_size().width == rect.size.width);

	memdelete(dock);
	memdelete(container);
}

} // namespace TestResponsiveContainerEditorPlugin

#endif // TOOLS_ENABLED
