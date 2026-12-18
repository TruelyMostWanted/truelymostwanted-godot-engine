/**************************************************************************/
/*  test_data_transfer_style.cpp                                          */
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

TEST_FORCE_LINK(test_data_transfer_style)

#ifdef TOOLS_ENABLED

#include "core/object/message_queue.h"
#include "editor/data/data_transfer_style.h"

namespace TestDataTransferStyle {

static void add_rows(Container *p_body, int p_count) {
	for (int i = 0; i < p_count; i++) {
		Control *row = memnew(Control);
		row->set_custom_minimum_size(Size2(200, 40));
		p_body->add_child(row);
	}
}

static void flush() {
	for (int i = 0; i < 4; i++) {
		MessageQueue::get_singleton()->flush();
	}
}

TEST_CASE("[SceneTree][DataTransferStyle] A dialog is as large as its content, centered, and never larger than the editor window") {
	Window *root = SceneTree::get_singleton()->get_root();
	const bool embedding = root->is_embedding_subwindows();
	root->set_embedding_subwindows(true);
	AcceptDialog *dialog = memnew(AcceptDialog);
	VBoxContainer *body = DataTransferStyle::make_scrolled_body(dialog);
	root->add_child(dialog);
	add_rows(body, 1);

	DataTransferStyle::popup_in_editor(dialog, Size2(300, 0));
	flush();
	const Size2i max_size = Size2i(Vector2(root->get_size()) * 0.9);
	const Size2i small = dialog->get_size();
	// Not checked: the width of `p_min_size`. Window::popup() fits a window to the usable screen rect, which is empty
	// under the headless display server, so the dialog keeps its content width here.
	CHECK(small.x >= int(dialog->get_contents_minimum_size().x));
	CHECK(small.y < max_size.y / 2);
	CHECK(Math::abs(dialog->get_position().x + small.x / 2 - root->get_size().x / 2) <= 1);
	CHECK(Math::abs(dialog->get_position().y + small.y / 2 - root->get_size().y / 2) <= 1);

	SUBCASE("Content added while it is open makes it taller, up to 90 % of the window; the body scrolls") {
		add_rows(body, 100);
		flush();
		CHECK(dialog->get_size().y > small.y);
		CHECK(dialog->get_size().y <= max_size.y);
		CHECK(dialog->get_position().y >= 0);
		CHECK(dialog->get_position().y + dialog->get_size().y <= root->get_size().y);

		// Less content again: the dialog shrinks back.
		while (body->get_child_count() > 1) {
			Node *row = body->get_child(body->get_child_count() - 1);
			body->remove_child(row);
			memdelete(row);
		}
		flush();
		CHECK(dialog->get_size().y == small.y);
	}

	SUBCASE("Opened again with a long body it starts at most 90 % of the window") {
		dialog->hide();
		add_rows(body, 100);
		DataTransferStyle::popup_in_editor(dialog, Size2(300, 0));
		flush();
		CHECK(dialog->get_size().y <= max_size.y);
		CHECK(dialog->get_size().y > small.y);
	}

	memdelete(dialog);
	root->set_embedding_subwindows(embedding);
}

} //namespace TestDataTransferStyle

#endif // TOOLS_ENABLED
