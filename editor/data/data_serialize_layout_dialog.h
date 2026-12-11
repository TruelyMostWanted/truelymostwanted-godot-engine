/**************************************************************************/
/*  data_serialize_layout_dialog.h                                        */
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

#include "core/io/resource.h"
#include "scene/gui/dialogs.h"

class Tree;

// `Edit...` of the Binary layout row in Serialize As (#868, `serialize-dialog-binary.png`): the fields of the layout with their
// type and size. Text fields take their size here; number fields can be made narrower. The layout is a BinaryLayout; the dialog
// reaches it only through its methods, so the editor does not depend on the module.
class DataSerializeLayoutDialog : public AcceptDialog {
	GDCLASS(DataSerializeLayoutDialog, AcceptDialog);

	Ref<Resource> layout;
	Tree *fields_tree = nullptr;
	bool filling = false;

	void _fill();
	void _item_edited();

protected:
	static void _bind_methods();

public:
	void popup_for(const Ref<Resource> &p_layout);

	DataSerializeLayoutDialog();
};
