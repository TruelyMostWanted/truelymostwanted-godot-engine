/**************************************************************************/
/*  test_data_tree_ini_patch.cpp                                          */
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

TEST_FORCE_LINK(test_data_tree_ini_patch)

#ifdef TOOLS_ENABLED

#include "core/io/ini_format.h"
#include "core/os/os.h"
#include "editor/data/data_tree_adapter.h"

namespace TestDataTreeINIPatch {

// Comments above keys and headers, a section with a sub-section, a file comment above the first header.
static const char *commented_text = "; Game settings\n[player]\n; Health points\nhp=100\n; Display name\nname=\"Knight\"\nmana=5\n\n; The bag\n[player/bag]\nslots=4\n\n[enemy]\nhp=10\n";

struct Fixture {
	Ref<INI> ini;
	Ref<DataTreeAdapter> adapter;

	explicit Fixture(const String &p_text, bool p_keep = true) {
		ini.instantiate();
		REQUIRE(ini->parse(p_text, p_keep) == OK);
		adapter = DataTreeAdapter::create_for(ini);
		REQUIRE(adapter.is_valid());
	}

	String segments(const PackedStringArray &p_path) const {
		LocalVector<DataTreeAdapter::Entry> entries;
		adapter->get_children(p_path, 0, -1, entries);
		PackedStringArray names;
		for (const DataTreeAdapter::Entry &entry : entries) {
			names.push_back(entry.segment);
		}
		return String(",").join(names);
	}
};

TEST_CASE("[DataTreeAdapter][INI] Moving a key keeps its comment and the other lines") {
	Fixture f(commented_text);
	CHECK(f.segments(PackedStringArray({ "player" })) == "hp,name,mana,bag");

	// After the last key: the comment above hp goes with it.
	CHECK(f.adapter->move(PackedStringArray({ "player", "hp" }), 2) == OK);
	CHECK(f.ini->get_parsed_text() == "; Game settings\n[player]\n; Display name\nname=\"Knight\"\nmana=5\n; Health points\nhp=100\n\n; The bag\n[player/bag]\nslots=4\n\n[enemy]\nhp=10\n");
	CHECK(f.segments(PackedStringArray({ "player" })) == "name,mana,hp,bag");
	CHECK(int(f.ini->get_value("player", "hp")) == 100);
	CHECK(f.adapter->get_text_notice().is_empty());

	// Already there: the text stays.
	const String before = f.ini->get_parsed_text();
	CHECK(f.adapter->move(PackedStringArray({ "player", "name" }), 0) == OK);
	CHECK(f.ini->get_parsed_text() == before);
	CHECK(f.adapter->get_text_notice().is_empty());

	// Before the first key.
	CHECK(f.adapter->move(PackedStringArray({ "player", "mana" }), 0) == OK);
	CHECK(f.ini->get_parsed_text().begins_with("; Game settings\n[player]\nmana=5\n; Display name\nname=\"Knight\"\n; Health points\nhp=100\n\n"));
	CHECK(f.segments(PackedStringArray({ "player" })) == "mana,name,hp,bag");
	CHECK(f.adapter->get_text_notice().is_empty());
}

TEST_CASE("[DataTreeAdapter][INI] Moving a section takes its comments and the sections under it") {
	Fixture f(commented_text);
	CHECK(f.segments(PackedStringArray()) == "player,enemy");

	CHECK(f.adapter->move(PackedStringArray({ "enemy" }), 0) == OK);
	CHECK(f.ini->get_parsed_text() == "[enemy]\nhp=10\n\n; Game settings\n[player]\n; Health points\nhp=100\n; Display name\nname=\"Knight\"\nmana=5\n\n; The bag\n[player/bag]\nslots=4\n");
	CHECK(f.segments(PackedStringArray()) == "enemy,player");
	CHECK(f.adapter->get_text_notice().is_empty());

	// Back to the end.
	CHECK(f.adapter->move(PackedStringArray({ "enemy" }), 1) == OK);
	CHECK(f.ini->get_parsed_text() == "; Game settings\n[player]\n; Health points\nhp=100\n; Display name\nname=\"Knight\"\nmana=5\n\n; The bag\n[player/bag]\nslots=4\n\n[enemy]\nhp=10\n");

	// [player/bag] and its comment move with [player].
	CHECK(f.adapter->move(PackedStringArray({ "player" }), 1) == OK);
	CHECK(f.ini->get_parsed_text() == "[enemy]\nhp=10\n\n; Game settings\n[player]\n; Health points\nhp=100\n; Display name\nname=\"Knight\"\nmana=5\n\n; The bag\n[player/bag]\nslots=4\n");
	CHECK(int(f.ini->get_value("player/bag", "slots")) == 4);
	CHECK(f.adapter->get_text_notice().is_empty());
}

TEST_CASE("[DataTreeAdapter][INI] Moving keys and sections keeps CRLF line endings") {
	Fixture f("[a]\r\nx=1\r\ny=2\r\n\r\n[b]\r\nz=3\r\n");
	CHECK(f.adapter->move(PackedStringArray({ "a", "y" }), 0) == OK);
	CHECK(f.ini->get_parsed_text() == "[a]\r\ny=2\r\nx=1\r\n\r\n[b]\r\nz=3\r\n");
	CHECK(f.adapter->move(PackedStringArray({ "a" }), 1) == OK);
	CHECK(f.ini->get_parsed_text() == "[b]\r\nz=3\r\n\r\n[a]\r\ny=2\r\nx=1\r\n");
	CHECK(f.adapter->get_text_notice().is_empty());
}

TEST_CASE("[DataTreeAdapter][INI] Moving a key before the first section") {
	Fixture f("; Version\nversion=2\nname=\"x\"\n\n[a]\nk=1\n");
	CHECK(f.segments(PackedStringArray()) == "version,name,a");
	CHECK(f.adapter->move(PackedStringArray({ "name" }), 0) == OK);
	CHECK(f.ini->get_parsed_text() == "name=\"x\"\n; Version\nversion=2\n\n[a]\nk=1\n");
	CHECK(f.segments(PackedStringArray()) == "name,version,a");
	CHECK(f.adapter->get_text_notice().is_empty());
}

TEST_CASE("[DataTreeAdapter][INI] Moving a list item keeps the comments of every item") {
	Fixture f("; Items\n[Items/0]\n; The sword\nName=\"Sword\"\n\n[Items/1]\nName=\"Shield\"\n\n[Items/2]\n; Wooden\nName=\"Bow\"\n");
	CHECK(f.adapter->move(PackedStringArray({ "Items", "2" }), 0) == OK);
	CHECK(String(f.ini->get_value("Items/0", "Name")) == "Bow");
	CHECK(String(f.ini->get_value("Items/1", "Name")) == "Sword");
	CHECK(String(f.ini->get_value("Items/2", "Name")) == "Shield");
	CHECK(f.ini->get_parsed_text() == "[Items/0]\n; Wooden\nName=\"Bow\"\n\n; Items\n[Items/1]\n; The sword\nName=\"Sword\"\n\n[Items/2]\nName=\"Shield\"\n");
	CHECK(f.adapter->get_text_notice().is_empty());

	// Back down: the text is the one of the start.
	CHECK(f.adapter->move(PackedStringArray({ "Items", "0" }), 2) == OK);
	CHECK(String(f.ini->get_value("Items/0", "Name")) == "Sword");
	CHECK(String(f.ini->get_value("Items/2", "Name")) == "Bow");
	CHECK(f.ini->get_parsed_text() == "; Items\n[Items/0]\n; The sword\nName=\"Sword\"\n\n[Items/1]\nName=\"Shield\"\n\n[Items/2]\n; Wooden\nName=\"Bow\"\n");
	CHECK(f.adapter->get_text_notice().is_empty());
}

TEST_CASE("[DataTreeAdapter][INI] Moving an item of a list of keys") {
	Fixture f("; Tags\n[Tags]\n; first\n0=\"a\"\n1=\"b\"\n2=\"c\"\n");
	CHECK(f.adapter->move(PackedStringArray({ "Tags", "0" }), 2) == OK);
	CHECK(String(f.ini->get_value("Tags", "0")) == "b");
	CHECK(String(f.ini->get_value("Tags", "1")) == "c");
	CHECK(String(f.ini->get_value("Tags", "2")) == "a");
	CHECK(f.ini->get_parsed_text() == "; Tags\n[Tags]\n0=\"b\"\n1=\"c\"\n; first\n2=\"a\"\n");
	CHECK(f.adapter->get_text_notice().is_empty());
}

TEST_CASE("[DataTreeAdapter][INI] A move the text cannot show writes the file and sets the notice") {
	Fixture f(commented_text);
	// A sub-section is listed after the keys of its section: it cannot come first in the text.
	CHECK(f.adapter->move(PackedStringArray({ "player", "bag" }), 0) == OK);
	CHECK_FALSE(f.adapter->get_text_notice().is_empty());
	CHECK(int(f.ini->get_value("player/bag", "slots")) == 4);
	CHECK(int(f.ini->get_value("player", "hp")) == 100);
	f.adapter->clear_text_notice();
	CHECK(f.adapter->get_text_notice().is_empty());

	// Without kept text there is nothing to lose.
	Fixture plain(commented_text, false);
	CHECK(plain.adapter->move(PackedStringArray({ "enemy" }), 0) == OK);
	CHECK(plain.adapter->get_text_notice().is_empty());
	CHECK(plain.segments(PackedStringArray()) == "enemy,player");
}

TEST_CASE("[DataTreeAdapter][INI] Value, key and section edits keep the comments and set no notice") {
	Fixture f(commented_text);
	CHECK(f.adapter->set_value(PackedStringArray({ "player", "hp" }), 90) == OK);
	CHECK(f.ini->get_parsed_text().contains("; Health points\nhp=90\n"));
	CHECK(f.adapter->rename(PackedStringArray({ "player", "hp" }), "health") == OK);
	CHECK(f.ini->get_parsed_text().contains("; Health points\nhealth=90\n"));
	CHECK(f.adapter->add_value(PackedStringArray({ "player" }), "level", 3) == OK);
	CHECK(f.ini->get_parsed_text().contains("mana=5\nlevel=3\n"));
	CHECK(f.adapter->remove(PackedStringArray({ "player", "mana" })) == OK);
	CHECK(f.ini->get_parsed_text().contains("name=\"Knight\"\nlevel=3\n"));
	CHECK(f.adapter->rename(PackedStringArray({ "enemy" }), "boss") == OK);
	CHECK(f.ini->get_parsed_text().ends_with("[boss]\nhp=10\n"));
	CHECK(f.ini->get_parsed_text().begins_with("; Game settings\n[player]\n; Health points\n"));
	CHECK(f.adapter->get_text_notice().is_empty());

	// The same value is no edit: the text and the notice stay.
	const String before = f.ini->get_parsed_text();
	CHECK(f.adapter->set_value(PackedStringArray({ "player", "level" }), 3) == OK);
	CHECK(f.ini->get_parsed_text() == before);
	CHECK(f.adapter->get_text_notice().is_empty());
}

TEST_CASE("[DataTreeAdapter][INI] Moving a section of a big file") {
	String text = "; The file\n";
	for (int i = 0; i < 2000; i++) {
		text += vformat("; Section %d\n[section%d]\nkey=%d\nname=\"Item %d\"\n\n", i, i, i, i);
	}
	Fixture f(text);
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	CHECK(f.adapter->move(PackedStringArray({ "section1999" }), 0) == OK);
	const uint64_t move_time = OS::get_singleton()->get_ticks_usec() - start;
	CHECK(f.adapter->get_text_notice().is_empty());
	CHECK(f.ini->get_parsed_text().begins_with("; Section 1999\n[section1999]\nkey=1999\n"));
	CHECK(f.ini->get_parsed_text().contains("; The file\n; Section 0\n[section0]\n"));
	print_line(vformat("INI move in a file of 2000 sections: %d ms", (int)(move_time / 1000)));
}

} // namespace TestDataTreeINIPatch

#endif // TOOLS_ENABLED
