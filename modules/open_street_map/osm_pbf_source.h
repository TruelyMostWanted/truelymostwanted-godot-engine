/**************************************************************************/
/*  osm_pbf_source.h                                                      */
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

#include "osm_map_builder.h"

#include "core/io/file_access.h"

// The elements of an `.osm.pbf` file: a chain of packed blocks, each with its own list of texts. One block is held at a time.
class OSMPBFSource : public OSMSource {
public:
	// A part of the bytes of a block, whose numbers are read one after another.
	struct Bytes {
		const uint8_t *position = nullptr;
		const uint8_t *end = nullptr;

		bool is_empty() const { return position >= end; }
		bool read(uint64_t &r_value); // False at the end, or if the number is cut or too long.
		bool read_signed(int64_t &r_value); // Numbers near 0 are short, below it too.
		bool add_to(int64_t &r_value); // Reads the difference to the number before.
	};

	// The fields of a message, one after another.
	struct Message {
		Bytes rest;
		uint32_t field = 0;
		uint64_t value = 0; // 0 if the field has bytes.
		Bytes bytes; // Empty if the field has a number.
		bool damaged = false;

		bool next();
		int64_t get_signed() const { return int64_t(value >> 1) ^ -int64_t(value & 1); }

		Message() {}
		Message(const Bytes &p_bytes) :
				rest(p_bytes) {}
	};

private:
	struct Block {
		uint64_t offset = 0;
		uint32_t size = 0;
		uint32_t number = 0; // Counts all blocks of the file, from 1.
		int kinds = OSMElement::KIND_ALL; // What is in it, as soon as it was read once.
	};

	// Many places in one message: their numbers stand in one list each.
	struct Places {
		Bytes ids;
		Bytes latitudes;
		Bytes longitudes;
		Bytes tags; // Key and value of each tag, a 0 after each place. Empty if no place has a tag.
		bool has_tags = false;
		int64_t id = 0;
		int64_t latitude = 0;
		int64_t longitude = 0;
	};

	Ref<FileAccess> file;
	uint64_t length = 0;
	LocalVector<Block> blocks;
	int kinds = OSMElement::KIND_ALL;

	uint32_t block = 0;
	bool block_open = false;
	int block_kinds = 0;
	LocalVector<uint8_t> packed;
	LocalVector<uint8_t> unpacked;
	uint64_t unpacked_offset = 0; // Where the block in `unpacked` stands in the file.
	uint32_t unpacked_number = 0;
	LocalVector<Bytes> groups;
	uint32_t next_group = 0;
	Message group;
	Places dense;

	LocalVector<Bytes> texts;
	LocalVector<String> strings;
	LocalVector<bool> strings_ready;

	int64_t granularity = 100;
	int64_t latitude_offset = 0;
	int64_t longitude_offset = 0;

	static bool _read_block_head(const Ref<FileAccess> &p_file, String &r_type, uint64_t &r_size);
	bool _fail_damaged(); // Keeps an error that is there already.
	bool _has_room(const OSMElement &p_element);
	bool _unpack(const Block &p_block);
	bool _read_file_head(int &r_bounds_count);
	bool _open_block();
	double _get_degrees(int64_t p_value, int64_t p_offset) const;
	bool _get_string(uint64_t p_index, String &r_string);
	bool _add_tag(uint64_t p_key, uint64_t p_value, OSMElement &r_element);
	bool _read_dense_place(OSMElement &r_element);
	bool _read_element(int p_kind, Message p_message, OSMElement &r_element);

public:
	// True if the file starts with the head of a map. Map tiles have the same ending, but another content.
	static bool is_pbf(const Ref<FileAccess> &p_file);

	virtual bool open(const String &p_path) override;
	virtual bool restart(int p_kinds) override;
	virtual bool read_part(OSMElement &r_element, bool &r_found) override;
	virtual uint64_t get_position() const override { return block < blocks.size() ? blocks[block].offset : length; }
	virtual uint64_t get_length() const override { return length; }
};
