/**************************************************************************/
/*  audio_file_reader_wav.cpp                                             */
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

#include "audio_file_reader_wav.h"

#include "core/io/file_access_memory.h"
#include "scene/resources/audio/audio_sample_converter.h"
#include "scene/resources/audio/audio_stream_tags.h"

// RIFF INFO ids and the tag names AudioStreamWAV uses for them. The first id of a tag name is the one written.
// See https://www.recordingblogs.com/wiki/list-chunk-of-a-wave-file
// and https://wiki.hydrogenaudio.org/index.php?title=Tag_Mapping#Mapping_Tables
struct WAVInfoTag {
	const char *id;
	const char *name;
};

static const WAVInfoTag wav_info_tags[] = {
	{ "IARL", "location" },
	{ "IART", "artist" },
	{ "ICMS", "organization" },
	{ "ICMT", "comment" },
	{ "ICNT", "releasecountry" },
	{ "ICOP", "copyright" },
	{ "ICRD", "date" },
	{ "IENC", "encodedby" },
	{ "IENG", "engineer" },
	{ "IFRM", "tracktotal" },
	{ "IGNR", "genre" },
	{ "IKEY", "keywords" },
	{ "ILNG", "language" },
	{ "IMED", "media" },
	{ "IMUS", "composer" },
	{ "INAM", "title" },
	{ "IPRD", "album" },
	{ "IPRO", "producer" },
	{ "IPRT", "tracknumber" },
	{ "ISBJ", "description" },
	{ "ISFT", "encoder" },
	{ "ISRF", "media" },
	{ "ITCH", "encodedby" },
	{ "ITRK", "tracknumber" },
	{ "IWRI", "author" },
	{ "TLEN", "length" },
};

String AudioFileReaderWAV::get_info_id(const String &p_tag) {
	for (const WAVInfoTag &tag : wav_info_tags) {
		if (p_tag == tag.name) {
			return tag.id;
		}
	}
	if (p_tag.length() != 4) {
		return String();
	}
	for (int i = 0; i < 4; i++) {
		if (!is_ascii_upper_case(p_tag[i]) && !is_digit(p_tag[i])) {
			return String();
		}
	}
	return p_tag;
}

Ref<AudioStreamWAV> AudioFileReaderWAV::load_from_buffer(const Vector<uint8_t> &p_stream_data, const Dictionary &p_options) {
	// /* STEP 1, READ WAVE FILE */

	Ref<FileAccessMemory> file;
	file.instantiate();
	Error err = file->open_custom(p_stream_data.ptr(), p_stream_data.size());
	ERR_FAIL_COND_V_MSG(err != OK, Ref<AudioStreamWAV>(), "Cannot create memfile for WAV file buffer.");

	/* CHECK RIFF */
	char riff[5];
	riff[4] = 0;
	file->get_buffer((uint8_t *)&riff, 4); //RIFF

	if (riff[0] != 'R' || riff[1] != 'I' || riff[2] != 'F' || riff[3] != 'F') {
		ERR_FAIL_V_MSG(Ref<AudioStreamWAV>(), vformat("Not a WAV file. File should start with 'RIFF', but found '%s', in file of size %d bytes", riff, file->get_length()));
	}

	/* GET FILESIZE */

	// The file size in header is 8 bytes less than the actual size.
	// See https://docs.fileformat.com/audio/wav/
	const int FILE_SIZE_HEADER_OFFSET = 8;
	uint32_t file_size_header = file->get_32() + FILE_SIZE_HEADER_OFFSET;
	uint64_t file_size = file->get_length();
	if (file_size != file_size_header) {
		WARN_PRINT(vformat("File size %d is %s than the expected size %d.", file_size, file_size > file_size_header ? "larger" : "smaller", file_size_header));
	}

	/* CHECK WAVE */

	char wave[5];
	wave[4] = 0;
	file->get_buffer((uint8_t *)&wave, 4); //WAVE

	if (wave[0] != 'W' || wave[1] != 'A' || wave[2] != 'V' || wave[3] != 'E') {
		ERR_FAIL_V_MSG(Ref<AudioStreamWAV>(), vformat("Not a WAV file. Header should contain 'WAVE', but found '%s', in file of size %d bytes", wave, file->get_length()));
	}

	// Let users override potential loop points from the WAV.
	// We parse the WAV loop points only with "Detect From WAV" (0).
	int import_loop_mode = p_options.get("edit/loop_mode", 0);

	uint16_t format_bits = 0;
	uint16_t format_channels = 0;

	AudioStreamWAV::LoopMode loop_mode = AudioStreamWAV::LOOP_DISABLED;
	uint16_t compression_code = 1;
	bool format_found = false;
	bool data_found = false;
	uint32_t format_freq = 0;
	int64_t loop_begin = 0;
	int64_t loop_end = 0;
	int64_t frames = 0;

	Vector<float> data;

	HashMap<String, String> tag_map;

	while (!file->eof_reached()) {
		/* chunk */
		char chunk_id[4];
		file->get_buffer((uint8_t *)&chunk_id, 4); //RIFF

		/* chunk size */
		uint32_t chunksize = file->get_32();
		uint32_t file_pos = file->get_position(); //save file pos, so we can skip to next chunk safely

		if (file->eof_reached()) {
			//ERR_PRINT("EOF REACH");
			break;
		}

		if (chunk_id[0] == 'f' && chunk_id[1] == 'm' && chunk_id[2] == 't' && chunk_id[3] == ' ' && !format_found) {
			/* IS FORMAT CHUNK */

			//Issue: #7755 : Not a bug - usage of other formats (format codes) are unsupported in current importer version.
			//Consider revision for engine version 3.0
			compression_code = file->get_16();
			if (compression_code != 1 && compression_code != 3) {
				ERR_FAIL_V_MSG(Ref<AudioStreamWAV>(), "Format not supported for WAVE file (not PCM). Save WAVE files as uncompressed PCM or IEEE float instead.");
			}

			format_channels = file->get_16();
			if (format_channels != 1 && format_channels != 2) {
				ERR_FAIL_V_MSG(Ref<AudioStreamWAV>(), "Format not supported for WAVE file (not stereo or mono).");
			}

			format_freq = file->get_32(); //sampling rate

			file->get_32(); // average bits/second (unused)
			file->get_16(); // block align (unused)
			format_bits = file->get_16(); // bits per sample

			if (format_bits % 8 || format_bits == 0) {
				ERR_FAIL_V_MSG(Ref<AudioStreamWAV>(), "Invalid amount of bits in the sample (should be one of 8, 16, 24 or 32).");
			}

			if (compression_code == 3 && format_bits % 32) {
				ERR_FAIL_V_MSG(Ref<AudioStreamWAV>(), "Invalid amount of bits in the IEEE float sample (should be 32 or 64).");
			}

			/* Don't need anything else, continue */
			format_found = true;
		}

		if (chunk_id[0] == 'd' && chunk_id[1] == 'a' && chunk_id[2] == 't' && chunk_id[3] == 'a' && !data_found) {
			/* IS DATA CHUNK */
			data_found = true;

			if (!format_found) {
				ERR_PRINT("'data' chunk before 'format' chunk found.");
				break;
			}

			uint64_t remaining_bytes = file_size - file_pos;
			frames = chunksize;
			if (remaining_bytes < chunksize) {
				WARN_PRINT("Data chunk size is smaller than expected. Proceeding with actual data size.");
				frames = remaining_bytes;
			}

			ERR_FAIL_COND_V(format_channels == 0, Ref<AudioStreamWAV>());
			frames /= format_channels;
			frames /= (format_bits >> 3);

			/*print_line("chunksize: "+itos(chunksize));
			print_line("channels: "+itos(format_channels));
			print_line("bits: "+itos(format_bits));
			*/

			ERR_FAIL_COND_V(data.resize(frames * format_channels) != OK, Ref<AudioStreamWAV>());

			float *data_ptrw = data.ptrw();

			if (compression_code == 1) {
				if (format_bits == 8) {
					for (int64_t i = 0; i < frames * format_channels; i++) {
						// 8 bit samples are UNSIGNED

						data_ptrw[i] = int8_t(file->get_8() - 128) / 128.f;
					}
				} else if (format_bits == 16) {
					for (int64_t i = 0; i < frames * format_channels; i++) {
						//16 bit SIGNED

						data_ptrw[i] = int16_t(file->get_16()) / 32768.f;
					}
				} else {
					for (int64_t i = 0; i < frames * format_channels; i++) {
						//16+ bits samples are SIGNED
						// if sample is > 16 bits, just read extra bytes

						uint32_t s = 0;
						for (int b = 0; b < (format_bits >> 3); b++) {
							s |= ((uint32_t)file->get_8()) << (b * 8);
						}
						s <<= (32 - format_bits);

						data_ptrw[i] = (int32_t(s) >> 16) / 32768.f;
					}
				}
			} else if (compression_code == 3) {
				if (format_bits == 32) {
					for (int64_t i = 0; i < frames * format_channels; i++) {
						//32 bit IEEE Float

						data_ptrw[i] = file->get_float();
					}
				} else if (format_bits == 64) {
					for (int64_t i = 0; i < frames * format_channels; i++) {
						//64 bit IEEE Float

						data_ptrw[i] = file->get_double();
					}
				}
			}

			// This is commented out due to some weird edge case seemingly in FileAccessMemory, doesn't seem to have any side effects though.
			// if (file->eof_reached()) {
			// 	ERR_FAIL_V_MSG(Ref<AudioStreamWAV>(), "Premature end of file.");
			// }
		}

		if (import_loop_mode == 0 && chunk_id[0] == 's' && chunk_id[1] == 'm' && chunk_id[2] == 'p' && chunk_id[3] == 'l') {
			// Loop point info!

			/**
			 *	Consider exploring next document:
			 *		http://www-mmsp.ece.mcgill.ca/Documents/AudioFormats/WAVE/Docs/RIFFNEW.pdf
			 *	Especially on page:
			 *		16 - 17
			 *	Timestamp:
			 *		22:38 06.07.2017 GMT
			 **/

			for (int i = 0; i < 10; i++) {
				file->get_32(); // i wish to know why should i do this... no doc!
			}

			// only read 0x00 (loop forward), 0x01 (loop ping-pong) and 0x02 (loop backward)
			// Skip anything else because it's not supported, reserved for future uses or sampler specific
			// from https://sites.google.com/site/musicgapi/technical-documents/wav-file-format#smpl (loop type values table)
			uint32_t loop_type = file->get_32();
			if (loop_type == 0x00 || loop_type == 0x01 || loop_type == 0x02) {
				if (loop_type == 0x00) {
					loop_mode = AudioStreamWAV::LOOP_FORWARD;
				} else if (loop_type == 0x01) {
					loop_mode = AudioStreamWAV::LOOP_PINGPONG;
				} else if (loop_type == 0x02) {
					loop_mode = AudioStreamWAV::LOOP_BACKWARD;
				}
				loop_begin = file->get_32();
				loop_end = file->get_32();
			}
		}

		if (chunk_id[0] == 'L' && chunk_id[1] == 'I' && chunk_id[2] == 'S' && chunk_id[3] == 'T') {
			// RIFF 'LIST' chunk.
			// See https://www.recordingblogs.com/wiki/list-chunk-of-a-wave-file

			char list_id[4];
			file->get_buffer((uint8_t *)&list_id, 4);
			uint32_t end_of_chunk = file_pos + chunksize - 8;

			if (list_id[0] == 'I' && list_id[1] == 'N' && list_id[2] == 'F' && list_id[3] == 'O') {
				// 'INFO' list type.
				// The size of an entry can be arbitrary.
				while (file->get_position() < end_of_chunk) {
					ERR_BREAK_MSG(file->eof_reached(), "EOF reached while reading INFO chunk.");
					char info_id[4];
					file->get_buffer((uint8_t *)&info_id, 4);

					uint32_t text_size = file->get_32();
					if (text_size == 0) {
						continue;
					}

					Vector<char> text;
					ERR_FAIL_COND_V(text.resize(text_size) != OK, Ref<AudioStreamWAV>());
					file->get_buffer((uint8_t *)&text[0], text_size);

					// Skip padding byte if text_size is odd
					if (text_size & 1) {
						file->get_8();
					}

					// The data is always an ASCII string. ASCII is a subset of UTF-8.
					String tag;
					tag.append_utf8(&info_id[0], 4);

					// The text is NUL-terminated; a missing terminator is tolerated.
					uint32_t text_length = 0;
					while (text_length < text_size && text[text_length] != 0) {
						text_length++;
					}

					String tag_value;
					tag_value.append_utf8(&text[0], text_length);

					tag_map[tag] = tag_value;
				}
			}
		}

		// Move to the start of the next chunk. Note that RIFF requires a padding byte for odd
		// chunk sizes.
		file->seek(file_pos + chunksize + (chunksize & 1));
	}

	AudioSampleConverter converter;
	converter.data = std::move(data);
	converter.frames = frames;
	converter.format_bits = format_bits;
	converter.format_channels = format_channels;
	converter.format_freq = format_freq;
	converter.loop_mode = loop_mode;
	converter.loop_begin = loop_begin;
	converter.loop_end = loop_end;

	Ref<AudioStreamWAV> sample = converter.create_stream(p_options);
	if (sample.is_null()) {
		return sample;
	}

	if (!tag_map.is_empty()) {
		// Used to make the metadata tags more unified across different AudioStreams.
		Dictionary tag_dictionary;
		for (const KeyValue<String, String> &E : tag_map) {
			String tag_key = E.key;
			for (const WAVInfoTag &tag : wav_info_tags) {
				if (E.key == tag.id) {
					tag_key = tag.name;
					break;
				}
			}

			tag_dictionary[tag_key] = E.value;
		}
		sample->set_tags(tag_dictionary);
	}
	AudioStreamTags::read_file_tags(sample.ptr(), p_stream_data);

	return sample;
}
