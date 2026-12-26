/**************************************************************************/
/*  osm_pbf_source.cpp                                                    */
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

#include "osm_pbf_source.h"

#include "core/io/compression.h"
#include "core/io/text_file.h"

#include <zlib.h>

// The limits of the format. They are checked before any memory is taken.
static constexpr uint32_t MAX_HEAD_SIZE = 64 * 1024;
static constexpr uint32_t MAX_BLOCK_SIZE = 32 * 1024 * 1024;
// Not of the format: a list of empty texts or groups is tiny when it is packed. Usual blocks have some 10,000 texts.
static constexpr uint32_t MAX_BLOCK_ITEMS = 1024 * 1024;

bool OSMPBFSource::Bytes::read(uint64_t &r_value) {
	r_value = 0;
	for (int shift = 0; shift < 64 && position < end; shift += 7) {
		const uint8_t byte = *position++;
		r_value |= uint64_t(byte & 0x7f) << shift;
		if (byte < 0x80) {
			return true;
		}
	}
	return false;
}

bool OSMPBFSource::Bytes::read_signed(int64_t &r_value) {
	uint64_t value = 0;
	const bool found = read(value);
	r_value = int64_t(value >> 1) ^ -int64_t(value & 1);
	return found;
}

bool OSMPBFSource::Bytes::add_to(int64_t &r_value) {
	int64_t difference = 0;
	const bool found = read_signed(difference);
	r_value = int64_t(uint64_t(r_value) + uint64_t(difference)); // A damaged file may go beyond 64 bit.
	return found;
}

bool OSMPBFSource::Message::next() {
	if (rest.is_empty() || damaged) {
		return false;
	}
	uint64_t key = 0;
	uint64_t size = 0;
	value = 0;
	bytes = Bytes();
	damaged = !rest.read(key);
	field = key >> 3;
	damaged = damaged || field == 0;
	switch (key & 7) {
		case 0:
			damaged = damaged || !rest.read(value);
			return !damaged;
		case 1:
			size = 8;
			break;
		case 2:
			damaged = damaged || !rest.read(size);
			break;
		case 5:
			size = 4;
			break;
		default:
			damaged = true;
			break;
	}
	if (damaged || size > uint64_t(rest.end - rest.position)) {
		damaged = true;
		return false;
	}
	bytes.position = rest.position;
	bytes.end = rest.position + size;
	rest.position = bytes.end;
	return true;
}

// Before each block: how long this head is, the kind of the block and its size.
bool OSMPBFSource::_read_block_head(const Ref<FileAccess> &p_file, String &r_type, uint64_t &r_size) {
	uint8_t bytes[4] = {};
	if (p_file->get_buffer(bytes, 4) != 4) {
		return false;
	}
	const uint32_t size = (uint32_t(bytes[0]) << 24) | (uint32_t(bytes[1]) << 16) | (uint32_t(bytes[2]) << 8) | bytes[3];
	if (size == 0 || size > MAX_HEAD_SIZE) {
		return false;
	}
	LocalVector<uint8_t> head;
	head.resize(size);
	if (p_file->get_buffer(head.ptr(), size) != size) {
		return false;
	}
	Bytes all;
	all.position = head.ptr();
	all.end = head.ptr() + size;
	Message message(all);
	bool has_size = false;
	while (message.next()) {
		if (message.field == 1) {
			r_type = String::latin1(Span<char>((const char *)message.bytes.position, message.bytes.end - message.bytes.position));
		} else if (message.field == 3) {
			r_size = message.value;
			has_size = true;
		}
	}
	return !message.damaged && has_size;
}

bool OSMPBFSource::is_pbf(const Ref<FileAccess> &p_file) {
	p_file->seek(0);
	String type;
	uint64_t size = 0;
	return _read_block_head(p_file, type, size) && type == "OSMHeader";
}

bool OSMPBFSource::_fail_damaged() {
	return error == OK && _fail(ERR_FILE_CORRUPT, vformat("Block %d is damaged.", unpacked_number));
}

bool OSMPBFSource::_has_room(const OSMElement &p_element) {
	return p_element.get_part_count() < max_parts || _fail(ERR_OUT_OF_MEMORY, "An element has too many parts.");
}

static bool _inflate(const OSMPBFSource::Bytes &p_bytes, LocalVector<uint8_t> &r_unpacked) {
	// Not with Compression, which prints an error for a damaged block.
	z_stream stream = {};
	if (inflateInit(&stream) != Z_OK) {
		return false;
	}
	stream.next_in = const_cast<Bytef *>(p_bytes.position);
	stream.avail_in = p_bytes.end - p_bytes.position;
	stream.next_out = r_unpacked.ptr();
	stream.avail_out = r_unpacked.size();
	const int result = inflate(&stream, Z_FINISH);
	const bool complete = result == Z_STREAM_END && stream.avail_out == 0;
	inflateEnd(&stream);
	return complete;
}

bool OSMPBFSource::_unpack(const Block &p_block) {
	unpacked_offset = p_block.offset;
	unpacked_number = p_block.number;
	packed.resize(p_block.size);
	file->seek(p_block.offset);
	if (file->get_buffer(packed.ptr(), p_block.size) != p_block.size) {
		return _fail_damaged();
	}
	Bytes all;
	all.position = packed.ptr();
	all.end = packed.ptr() + packed.size();
	Message message(all);
	Bytes content;
	uint32_t method = 0;
	uint64_t size = 0;
	while (message.next()) {
		if (message.field == 2) {
			size = message.value;
		} else if (message.field == 1 || (message.field >= 3 && message.field <= 7)) {
			method = message.field;
			content = message.bytes;
		}
	}
	if (message.damaged || method == 0) {
		return _fail_damaged();
	}
	if (method == 1) {
		size = content.end - content.position;
	}
	if (size > MAX_BLOCK_SIZE) {
		return _fail(ERR_FILE_CORRUPT, vformat("The block at byte %d is larger than the format allows.", unpacked_offset));
	}
	if (method >= 4 && method <= 6) {
		return _fail(ERR_UNAVAILABLE, vformat("The file is packed with %s, only zlib and Zstandard are supported.", method == 4 ? "LZMA" : (method == 5 ? "bzip2" : "LZ4")));
	}
	if (size == 0 || content.is_empty()) {
		return _fail_damaged();
	}

	unpacked.resize(size);
	bool complete = true;
	if (method == 1) {
		memcpy(unpacked.ptr(), content.position, size);
	} else if (method == 3) {
		complete = _inflate(content, unpacked);
	} else {
		complete = Compression::decompress(unpacked.ptr(), size, content.position, content.end - content.position, Compression::MODE_ZSTD) == int64_t(size);
	}
	return complete || _fail_damaged();
}

// What the file needs from its reader, and which part of the world it has.
bool OSMPBFSource::_read_file_head(int &r_bounds_count) {
	Bytes all;
	all.position = unpacked.ptr();
	all.end = unpacked.ptr() + unpacked.size();
	Message message(all);
	while (message.next()) {
		if (message.field == 1) {
			r_bounds_count++;
			int64_t edges[5] = {};
			Message box(message.bytes);
			while (box.next()) {
				if (box.field >= 1 && box.field <= 4) {
					edges[box.field] = box.get_signed();
				}
			}
			if (box.damaged) {
				return _fail_damaged();
			}
			bounds.min_longitude = edges[1] / 1e9;
			bounds.max_longitude = edges[2] / 1e9;
			bounds.max_latitude = edges[3] / 1e9;
			bounds.min_latitude = edges[4] / 1e9;
		} else if (message.field == 4) {
			const int64_t size = message.bytes.end - message.bytes.position;
			const String feature = String::latin1(Span<char>((const char *)message.bytes.position, MIN(size, 100)));
			if (feature == "HistoricalInformation") {
				return _fail(ERR_UNAVAILABLE, "The file holds old versions of the map, they are not supported.");
			}
			if (feature != "OsmSchema-V0.6" && feature != "DenseNodes") {
				return _fail(ERR_UNAVAILABLE, vformat("The file needs \"%s\", which is not supported.", feature));
			}
		}
	}
	return !message.damaged || _fail_damaged();
}

bool OSMPBFSource::open(const String &p_path) {
	Error open_error = OK;
	file = FileAccess::open(p_path, FileAccess::READ, &open_error);
	if (file.is_null()) {
		return _fail(open_error, "The file cannot be opened.");
	}
	length = file->get_length();

	int bounds_count = 0;
	uint64_t offset = 0;
	uint32_t number = 0;
	while (offset < length) {
		file->seek(offset);
		String type;
		uint64_t size = 0;
		if (!_read_block_head(file, type, size)) {
			return _fail(ERR_FILE_CORRUPT, vformat("The head of the block at byte %d is damaged.", offset));
		}
		Block found;
		found.offset = file->get_position();
		found.number = ++number;
		if (size > MAX_BLOCK_SIZE) {
			return _fail(ERR_FILE_CORRUPT, vformat("The block at byte %d is larger than the format allows.", found.offset));
		}
		if (size > length - found.offset) {
			return _fail(ERR_FILE_CORRUPT, "The file ends too early.");
		}
		found.size = size;
		if (type == "OSMData") {
			blocks.push_back(found);
		} else if (type == "OSMHeader" && (!_unpack(found) || !_read_file_head(bounds_count))) {
			return false;
		}
		offset = found.offset + size;
	}
	// A file made of several parts names each of them.
	bounds.known = bounds_count == 1 && bounds.min_latitude <= bounds.max_latitude;
	return restart(OSMElement::KIND_ALL);
}

bool OSMPBFSource::restart(int p_kinds) {
	kinds = p_kinds;
	block = 0;
	block_open = false;
	return true;
}

// Unpacks the current block and finds its parts. They may stand in any order.
bool OSMPBFSource::_open_block() {
	groups.clear();
	texts.clear();
	granularity = 100;
	latitude_offset = 0;
	longitude_offset = 0;
	if (!_unpack(blocks[block])) {
		return false;
	}
	Bytes all;
	all.position = unpacked.ptr();
	all.end = unpacked.ptr() + unpacked.size();
	Message message(all);
	while (message.next()) {
		switch (message.field) {
			case 1: {
				Message list(message.bytes);
				while (list.next() && texts.size() <= MAX_BLOCK_ITEMS) {
					if (list.field == 1) {
						texts.push_back(list.bytes);
					}
				}
				message.damaged = list.damaged;
			} break;
			case 2:
				groups.push_back(message.bytes);
				break;
			case 17:
				granularity = int32_t(message.value);
				break;
			case 19:
				latitude_offset = message.value;
				break;
			case 20:
				longitude_offset = message.value;
				break;
			default:
				break;
		}
		if (texts.size() > MAX_BLOCK_ITEMS || groups.size() > MAX_BLOCK_ITEMS) {
			return _fail_damaged();
		}
	}
	if (message.damaged) {
		return _fail_damaged();
	}
	strings.resize(texts.size());
	strings_ready.resize(texts.size());
	for (bool &ready : strings_ready) {
		ready = false;
	}
	next_group = 0;
	group = Message();
	dense = Places();
	block_kinds = 0;
	block_open = true;
	return true;
}

static bool _is_text(const OSMPBFSource::Bytes &p_bytes) {
	const int64_t size = p_bytes.end - p_bytes.position;
	if (!TextFile::is_utf8(p_bytes.position, size)) {
		return false;
	}
	for (int64_t i = 0; i < size; i++) {
		const uint8_t byte = p_bytes.position[i];
		// Forms that only a damaged text has. String would print an error for them. The last byte is never the first one of a longer sign.
		if (byte == 0 || (byte == 0xe0 && p_bytes.position[i + 1] < 0xa0) || (byte == 0xed && p_bytes.position[i + 1] > 0x9f) || (byte == 0xf0 && p_bytes.position[i + 1] < 0x90) || (byte == 0xf4 && p_bytes.position[i + 1] > 0x8f)) {
			return false;
		}
	}
	return true;
}

double OSMPBFSource::_get_degrees(int64_t p_value, int64_t p_offset) const {
	return (double(p_offset) + double(granularity) * double(p_value)) / 1e9;
}

// Most passes need no text, so each one is made when it is used first.
bool OSMPBFSource::_get_string(uint64_t p_index, String &r_string) {
	if (p_index >= texts.size()) {
		return false;
	}
	if (!strings_ready[p_index]) {
		const Bytes &text = texts[p_index];
		if (!_is_text(text)) {
			return false;
		}
		strings[p_index] = text.is_empty() ? String() : String::utf8((const char *)text.position, text.end - text.position);
		strings_ready[p_index] = true;
	}
	r_string = strings[p_index];
	return true;
}

bool OSMPBFSource::_add_tag(uint64_t p_key, uint64_t p_value, OSMElement &r_element) {
	Pair<String, String> tag;
	if (!_has_room(r_element) || !_get_string(p_key, tag.first) || !_get_string(p_value, tag.second)) {
		return false;
	}
	r_element.tags.push_back(tag);
	return true;
}

bool OSMPBFSource::_read_dense_place(OSMElement &r_element) {
	r_element.clear(OSMElement::KIND_NODE);
	if (!dense.ids.add_to(dense.id) || !dense.latitudes.add_to(dense.latitude) || !dense.longitudes.add_to(dense.longitude)) {
		return false;
	}
	r_element.id = dense.id;
	r_element.latitude = _get_degrees(dense.latitude, latitude_offset);
	r_element.longitude = _get_degrees(dense.longitude, longitude_offset);
	while (dense.has_tags) {
		uint64_t key = 0;
		uint64_t value = 0;
		if (!dense.tags.read(key)) {
			return false;
		}
		if (key == 0) {
			break;
		}
		if (!dense.tags.read(value) || !_add_tag(key, value, r_element)) {
			return false;
		}
	}
	// All lists end with the last place.
	return !dense.ids.is_empty() || (dense.latitudes.is_empty() && dense.longitudes.is_empty() && dense.tags.is_empty());
}

bool OSMPBFSource::_read_element(int p_kind, Message p_message, OSMElement &r_element) {
	r_element.clear(p_kind);
	Bytes keys;
	Bytes values;
	Bytes roles;
	Bytes ids; // The points of a line or the members of a relation.
	Bytes types;
	bool has_id = false;
	while (p_message.next()) {
		switch (p_message.field) {
			case 1:
				r_element.id = p_kind == OSMElement::KIND_NODE ? p_message.get_signed() : int64_t(p_message.value);
				has_id = true;
				break;
			case 2:
				keys = p_message.bytes;
				break;
			case 3:
				values = p_message.bytes;
				break;
			case 8:
				if (p_kind == OSMElement::KIND_NODE) {
					r_element.latitude = _get_degrees(p_message.get_signed(), latitude_offset);
				} else if (p_kind == OSMElement::KIND_WAY) {
					ids = p_message.bytes;
				} else {
					roles = p_message.bytes;
				}
				break;
			case 9:
				if (p_kind == OSMElement::KIND_NODE) {
					r_element.longitude = _get_degrees(p_message.get_signed(), longitude_offset);
				} else if (p_kind == OSMElement::KIND_RELATION) {
					ids = p_message.bytes;
				}
				break;
			case 10:
				if (p_kind == OSMElement::KIND_RELATION) {
					types = p_message.bytes;
				}
				break;
			default:
				break;
		}
	}
	if (p_message.damaged || !has_id) {
		return false;
	}

	while (!keys.is_empty()) {
		uint64_t key = 0;
		uint64_t value = 0;
		if (!keys.read(key) || !values.read(value) || !_add_tag(key, value, r_element)) {
			return false;
		}
	}
	int64_t id = 0;
	while (!ids.is_empty()) {
		if (!_has_room(r_element) || !ids.add_to(id)) {
			return false;
		}
		if (p_kind == OSMElement::KIND_WAY) {
			r_element.refs.push_back(id);
			continue;
		}
		OSMElement::Member member;
		uint64_t role = 0;
		uint64_t type = 0;
		if (!roles.read(role) || !types.read(type) || type > 2 || !_get_string(role, member.role)) {
			return false;
		}
		member.id = id;
		member.kind = type == 0 ? OSMElement::KIND_NODE : (type == 1 ? OSMElement::KIND_WAY : OSMElement::KIND_RELATION);
		r_element.members.push_back(member);
	}
	return values.is_empty() && roles.is_empty() && types.is_empty();
}

// Stops after each block too, the largest part that has to be done at once.
bool OSMPBFSource::read_part(OSMElement &r_element, bool &r_found) {
	r_found = false;
	while (error == OK && block < blocks.size()) {
		if (!block_open) {
			// Nothing of these kinds is in it, so it stays packed.
			if ((blocks[block].kinds & kinds) == 0) {
				block++;
				continue;
			}
			return _open_block();
		}
		if (!dense.ids.is_empty()) {
			r_found = _read_dense_place(r_element);
			return r_found || _fail_damaged();
		}
		if (group.next()) {
			const int kind = group.field <= 2 ? OSMElement::KIND_NODE : (group.field == 3 ? OSMElement::KIND_WAY : (group.field == 4 ? OSMElement::KIND_RELATION : 0));
			block_kinds |= kind;
			if ((kind & kinds) == 0) {
				continue;
			}
			if (group.field != 2) {
				r_found = _read_element(kind, group.bytes, r_element);
				return r_found || _fail_damaged();
			}
			dense = Places();
			Message lists(group.bytes);
			while (lists.next()) {
				if (lists.field == 1) {
					dense.ids = lists.bytes;
				} else if (lists.field == 8) {
					dense.latitudes = lists.bytes;
				} else if (lists.field == 9) {
					dense.longitudes = lists.bytes;
				} else if (lists.field == 10) {
					dense.tags = lists.bytes;
				}
			}
			if (lists.damaged) {
				return _fail_damaged();
			}
			dense.has_tags = !dense.tags.is_empty();
			continue;
		}
		if (group.damaged) {
			return _fail_damaged();
		}
		if (next_group < groups.size()) {
			group = Message(groups[next_group++]);
			continue;
		}
		blocks[block].kinds = block_kinds;
		block++;
		block_open = false;
	}
	return false;
}
