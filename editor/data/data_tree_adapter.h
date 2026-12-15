/**************************************************************************/
/*  data_tree_adapter.h                                                   */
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

#include "core/io/data_table_schema.h"
#include "core/io/resource.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

class CSV;
class XMLElement;

// The tree model of the data formats in the editor (#463, #476): every format shows the same node kinds, the
// same paths and the same edits, while the data stays the Variant tree inside each format resource. One subclass
// per format; the YAML and TOML modules register theirs with register_adapter(). Editor only, not bound.
//
// A path is a list of segments: a key, a decimal index or a format-specific name (XML "@attribute", "Tag[1]").
// Its text form (join_path()) separates segments with "/" and escapes "~" as "~0" and "/" as "~1", as
// YAML.get_value() does. format_path() shows a path in the syntax of the file.
//
// Edits go through the format's own API (INI.set_value(), YAML.set_value(), TOML.set_value(), XMLElement,
// CSV.set_cell(), JSON.set_data()); each edit makes the resource emit `changed`.
class DataTreeAdapter : public RefCounted {
	GDCLASS(DataTreeAdapter, RefCounted);

public:
	enum NodeKind {
		NODE_KIND_NAMED, // Children by key: Dictionary, INI section, XML element, TOML table.
		NODE_KIND_INDEXED, // Children by index: Array of containers, INI/CSV list, XML element of same-tag children.
		NODE_KIND_VALUE, // A leaf: a scalar, or an Array that holds no containers.
	};

	struct Entry {
		String segment; // The last segment of the node's path.
		String key; // The name the tree shows (the segment, or "Document 2" and the like).
		String type;
		String value; // The value as one short line.
		Variant data; // The node in the format's data (internal; use get_value() for the value).
		NodeKind kind = NODE_KIND_VALUE;
		int child_count = 0;
		int issue_count = 0; // Problems the format found in this node (Markdown checks); the dock shows a warning icon.
		String issue; // The first of them.
	};

	typedef Ref<DataTreeAdapter> (*CreateFunc)(const Ref<Resource> &p_resource);

	static constexpr int MAX_VALUE_LENGTH = 200;
	static constexpr int MAX_VALUE_SPANS = 64; // Places a value edit tries at least in a text (#824).

private:
	struct Factory {
		// No default member initializers: GCC rejects them in a static inline array of this nested type. Static storage is zero.
		const char *class_name;
		CreateFunc create;
	};
	static constexpr int MAX_FACTORIES = 8;
	static inline Factory factories[MAX_FACTORIES];
	static inline int factory_count = 0;

	struct Patch {
		String text;
		int from = -1;
		int to = -1;
		Variant fragment;
		bool had_text = false; // The format had kept text to patch.
		bool staged = false; // text is the result of the edit being made.
		bool failed = false; // The edit could not be patched.
	};
	Patch patch;
	int batch_depth = 0;
	bool batch_dirty = false;
	bool batch_failed = false;
	bool batch_had_text = false;
	String batch_text; // The text after the edits of the batch so far (empty: the kept text).
	String text_notice;

	bool _verify_patch(const String &p_text, int p_from, int p_to, const Variant &p_fragment) const;
	void _flush_edit(bool p_ok, const String &p_text, bool p_had_text);
	// The kind of p_node; the root (p_root) is a container whenever it is a Dictionary or an Array.
	NodeKind _get_kind_at(const Variant &p_node, bool p_root) const;
	void _find_in(const Variant &p_node, const String &p_query, int p_max, PackedStringArray &r_path, Vector<PackedStringArray> &r_paths) const;

protected:
	Ref<Resource> resource;

	// The node at p_path; false if there is none (a VALUE node has no children).
	bool _resolve(const PackedStringArray &p_path, Variant &r_node) const;
	static PackedInt32Array make_types(std::initializer_list<Variant::Type> p_types);
	// The key of p_dictionary whose text is p_segment (keys need not be Strings, as in YAML).
	static bool find_key(const Dictionary &p_dictionary, const String &p_segment, Variant &r_key);
	// Gives the values of a list (is_list()) the keys "0" .. "n-1" again, in p_values order.
	static void renumber(Dictionary p_list, const Vector<Variant> &p_values);
	// p_value as one short line (at most MAX_VALUE_LENGTH characters).
	static String short_text(const Variant &p_value);
	static PackedStringArray parent_of(const PackedStringArray &p_path);

	Entry _make_entry(const String &p_segment, const Variant &p_node, int p_depth) const;

	// The node of the empty path.
	virtual Variant _get_root() const { return Variant(); }
	// By default: a Dictionary is NAMED, an Array holding a Dictionary or Array is INDEXED, the rest is a VALUE.
	virtual NodeKind _get_kind(const Variant &p_node) const;
	virtual int _get_child_count(const Variant &p_node) const;
	// Entries of the children p_from .. p_end - 1; p_depth is the depth of the children (1 for top-level nodes).
	virtual void _get_children(const Variant &p_node, int p_depth, int p_from, int p_end, LocalVector<Entry> &r_entries) const;
	virtual bool _get_child(const Variant &p_node, const String &p_segment, Variant &r_child) const;
	// The value of a VALUE node (XML: the text of a text-only element).
	virtual Variant _get_node_value(const Variant &p_node) const { return p_node; }
	// The type and key of an entry in the terms of the format ("Section", "Table", "Document 2").
	virtual void _decorate(Entry &r_entry, int p_depth) const {}
	// A new empty container for add_container().
	virtual Variant _new_container(NodeKind p_kind);
	// Hands the data to the format after the tree from _get_root() was changed in place.
	virtual void _commit() {}
	// A node as plain data (copies): an INDEXED node as an Array, a NAMED one as a Dictionary, nested the same way.
	virtual Variant _get_data(const Variant &p_node) const;
	// Replaces the data of the format as a whole (the container of the empty path): JSON.set_data(), TextDataFile.set_data().
	virtual Error _set_root(const Variant &p_data);

	// Text-preserving edits (#477, #577): a subclass locates the entry of an edit in the kept text of the format,
	// splices it, stages the result with _stage_patch() (or _fail_patch() when it cannot) and then makes the edit
	// in the data; _commit() calls _finish_edit(), which verifies the staged text and keeps it, or drops the kept
	// text (the next save encodes the data) and sets the notice.
	static constexpr int64_t WHOLE_VERIFY_SIZE = 256 * 1024; // Up to this size the staged text is parsed as a whole.
	static constexpr int64_t MAX_PATCH_SIZE = 4 * 1024 * 1024; // Above this size the kept text is dropped.

	// The text the file was read from, empty if the format keeps none (or it has a parse error).
	virtual String _get_kept_text() const { return String(); }
	// Keeps p_text, which was verified to read as the data, as the text of the format.
	virtual void _set_kept_text(const String &p_text) {}
	// Forgets the kept text, so a save writes the data.
	virtual void _drop_kept_text() {}
	// Parses p_text as a whole / a part of a text of the format into r_data; false if the format cannot.
	virtual bool _parse_text(const String &p_text, Variant &r_data) const { ERR_FAIL_V_MSG(false, "The format keeps no text to patch."); }
	virtual bool _parse_fragment(const String &p_text, Variant &r_data) const { ERR_FAIL_V_MSG(false, "The format keeps no text to patch."); }
	// True if both are the same data (numbers by value, as a text file cannot tell an int from a float).
	virtual bool _is_same_data(const Variant &p_a, const Variant &p_b) const;
	// Value-only edits (#824, decision of 2026-12-15): YAML, TOML and XML replace only the text of the edited value, so
	// comments, blank lines and the spelling of the rest stay. The adapter makes the edit in the data, then tries the spans
	// that may hold the old value: a span is taken when the text with p_value_text there reads as the edited data.
	bool rewrite_allowed = true;
	String refusal;
	// True if p_text reads as the data after the edit (the kept text of the format is still the one before it).
	virtual bool _reads_as_edited(const String &p_text) const { return false; }
	// The first of p_spans (begin, end in p_text) that gives a text reading as the edited data; false if none does.
	bool _patch_value(const String &p_text, const Vector<Vector2i> &p_spans, const String &p_value_text, String &r_text) const;
	// The value spans of the lines `<key>: value` (YAML) or `<key> = value` (TOML) in p_text from line p_from_line to
	// p_to_line (-1: the end): after the separator, before a trailing comment. A quoted or a dotted key counts by its last name.
	static void _find_key_value_spans(const String &p_text, const String &p_key, bool p_toml, int p_from_line, int p_to_line, Vector<Vector2i> &r_spans);
	// Sets the reason the dock shows for a refused edit and returns p_error.
	Error _refuse(const String &p_reason, Error p_error = ERR_UNAVAILABLE);

	// Emits `changed` of the resource.
	void _emit_changed();
	// An edit could not keep the text of the file: sets the notice (comments and formatting are rewritten on save).
	void _set_lost_notice();

	// The text to patch in: the kept text, or the text of the running batch. False: nothing to patch (no kept text,
	// or an earlier edit of the batch failed).
	bool _begin_patch(String &r_text);
	// Replaces [p_from, p_to) of r_text with p_text, whose line breaks become the line ending of r_text. Returns the
	// length that was inserted.
	static int _splice(String &r_text, int p_from, int p_to, const String &p_text);
	// Stages p_text as the result of the edit about to be made. The changed part is [p_from, p_to) of p_text; it must
	// read as p_fragment (p_from < 0: the whole text must read as the data).
	void _stage_patch(const String &p_text, int p_from, int p_to, const Variant &p_fragment);
	// The edit cannot be patched: the kept text is dropped when the edit is made.
	void _fail_patch();
	// Forgets a staged patch of an edit that did not change the data.
	void _clear_patch();
	// Verifies the staged text and keeps it (a batch: at its end); else drops the kept text. Emits `changed`.
	void _finish_edit();

public:
	// True if the keys of p_dictionary are exactly "0" .. "n-1" (n > 0): a list in INI and path CSV.
	static bool is_list(const Dictionary &p_dictionary);
	// The values of a list (is_list()) in index order.
	static Vector<Variant> get_list_values(const Dictionary &p_list);

	// Registers the adapter of a format class (and its subclasses). For modules; the core formats are built in.
	static void register_adapter(const char *p_class_name, CreateFunc p_create);
	// The adapter of p_resource, null if the format has no tree (a CSV without the header Path,Key,Value).
	static Ref<DataTreeAdapter> create_for(const Ref<Resource> &p_resource);

	static String escape_segment(const String &p_segment);
	static String unescape_segment(const String &p_segment);
	// "a/b~1c/0" for ["a", "b/c", "0"]; the empty path is "".
	static String join_path(const PackedStringArray &p_path);
	static PackedStringArray split_path(const String &p_text);

	// One verify and one `changed` for the edits between begin_batch() and end_batch() (set_container, paste, undo of
	// a bulk action). They may be nested.
	void begin_batch();
	void end_batch();
	// Set when an edit could not keep the text of the file (comments and formatting are rewritten on save); empty
	// otherwise. clear_text_notice() after a save.
	String get_text_notice() const { return text_notice; }
	// The problems the format found in the whole file (shown in the dock status); 0 for the formats without checks.
	virtual int get_issue_count() const { return 0; }
	// Why the file cannot be shown or edited (a parse error of a format that has no parsed resource); empty when it can.
	virtual String get_error_message() const { return String(); }
	void clear_text_notice() { text_notice = String(); }
	// False: a value edit that cannot replace only its value in the text (a block text, a value over several lines, an
	// alias) changes nothing and returns ERR_SKIP, so the dock can ask before comments are lost (#824). True by default.
	void set_rewrite_allowed(bool p_allowed) { rewrite_allowed = p_allowed; }
	// Why the last edit was refused, in words for the dock (an XML root cannot be deleted); empty if none. Clears it.
	String take_refusal();

	// Sets the format resource; create_for() calls it.
	virtual void setup(const Ref<Resource> &p_resource) { resource = p_resource; }
	Ref<Resource> get_resource() const { return resource; }

	// The entry of the node at p_path (the root with an empty path). False if there is no such node.
	bool get_entry(const PackedStringArray &p_path, Entry &r_entry) const;
	NodeKind get_kind(const PackedStringArray &p_path) const;
	int get_child_count(const PackedStringArray &p_path) const;
	// The children of p_path from index p_from, at most p_count (all with -1).
	void get_children(const PackedStringArray &p_path, int p_from, int p_count, LocalVector<Entry> &r_entries) const;
	Variant get_value(const PackedStringArray &p_path) const;
	// Paths of the nodes whose key or value contains p_query (case-insensitive; values of VALUE nodes only),
	// depth-first in document order, at most p_max.
	Vector<PackedStringArray> find(const String &p_query, int p_max) const;
	// True for a key that a path shows without quotes: letters, digits, `_` and `-`, not starting with a digit.
	static bool is_plain_name(const String &p_segment);
	// p_path in the syntax of the file. By default as JSON and YAML: `a.b[0]`, `a["b.c"]`.
	virtual String format_path(const PackedStringArray &p_path) const;
	// The Variant types a value of p_path may take (for a type picker). Empty: any type.
	virtual PackedInt32Array get_value_types(const PackedStringArray &p_path) const { return PackedInt32Array(); }

	// The children of the container at p_path as plain data (copies, get_value() gives the node itself): an Array for an
	// INDEXED container, else a Dictionary (key -> value, containers nested). Null when there is no such node. XML: the
	// attributes and the text-only child elements (their names unescaped as in DataTableXml), a list as an Array of them.
	virtual Variant get_container(const PackedStringArray &p_path) const;
	// Replaces the children of the container at p_path by p_data (an Array or Dictionary as get_container() gives it); the
	// rest of the file stays (other keys, sections, sibling elements, comments). `p_origin` is, for each row of p_data (an
	// element of the Array, an entry of the Dictionary), the index of the child it was, or -1 for a new one; empty: by position
	// for an Array, by key for a Dictionary. The formats that hold their data as a whole (JSON, YAML, TOML) replace the node.
	virtual Error set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin = PackedInt32Array());
	// Replaces the value at p_path.
	virtual Error set_value(const PackedStringArray &p_path, const Variant &p_value);
	// Adds a value to the container at p_path: under p_key, or at the end of an INDEXED container (p_key unused).
	virtual Error add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value);
	// Adds an empty NAMED or INDEXED container, like add_value().
	virtual Error add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind);
	// Renames the node at p_path (not an item of an INDEXED container). The order of the siblings stays.
	virtual Error rename(const PackedStringArray &p_path, const String &p_key);
	virtual Error remove(const PackedStringArray &p_path);
	// Moves the node at p_path to position p_index among its siblings.
	virtual Error move(const PackedStringArray &p_path, int p_index);
};

// JSON: the Variant tree of `data`. While the JSON keeps its parsed text, set value, rename, add, remove and move
// patch that text (#577): the rest of the file stays byte-identical (key order, spacing, number spelling, line
// endings). If an edit cannot be patched or does not verify, the kept text is dropped and the notice is set.
class JSONTreeAdapter : public DataTreeAdapter {
	GDCLASS(JSONTreeAdapter, DataTreeAdapter);

	enum PatchKind {
		PATCH_SET_VALUE,
		PATCH_RENAME,
		PATCH_ADD,
		PATCH_REMOVE,
		PATCH_MOVE,
	};

	// Stages the patch of an edit of the entry at p_path in the kept text, or fails it (_fail_patch()); nothing
	// when the JSON keeps no text. p_value is the new value (SET_VALUE, ADD), p_key the new key (RENAME, ADD).
	void _stage(PatchKind p_kind, const PackedStringArray &p_path, const String &p_key, const Variant &p_value, int p_index);

protected:
	virtual Variant _get_root() const override;
	virtual void _commit() override;
	virtual Error _set_root(const Variant &p_data) override;
	virtual String _get_kept_text() const override;
	virtual void _set_kept_text(const String &p_text) override;
	virtual void _drop_kept_text() override;
	virtual bool _parse_text(const String &p_text, Variant &r_data) const override;
	virtual bool _parse_fragment(const String &p_text, Variant &r_data) const override;

public:
	virtual PackedInt32Array get_value_types(const PackedStringArray &p_path) const override;
	virtual Error set_value(const PackedStringArray &p_path, const Variant &p_value) override;
	virtual Error add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) override;
	virtual Error rename(const PackedStringArray &p_path, const String &p_key) override;
	virtual Error remove(const PackedStringArray &p_path) override;
	virtual Error move(const PackedStringArray &p_path, int p_index) override;
};

// The base of formats whose data is a flat list of (container name, key, value): INI sections and path CSV
// rows. A container name is split at "/" into segments ("MyItems/0", "res://a.gd" is "res:", "", "a.gd") and
// written back joined with "/", verbatim: "~" and "/" are escaped only in path text (join_path()), never in a
// stored name. The adapter builds the tree once per change of the data (event: the resource's `changed` signal).
// A container whose children are "0" .. "n-1" is a list; no count is stored. A value and a container with the same
// name: the container is shown.
class FlatDataTreeAdapter : public DataTreeAdapter {
	GDCLASS(FlatDataTreeAdapter, DataTreeAdapter);

	mutable bool dirty = true;
	mutable Dictionary root;
	mutable HashSet<const void *> containers; // Dictionary::id() of the containers of `root`.

	void _resource_changed() { dirty = true; }
	void _build() const;
	void _flatten(const Dictionary &p_container, const PackedStringArray &p_path, Vector<String> &r_names, Vector<Dictionary> &r_values) const;

protected:
	// For _build_flat(): adds p_value under p_key in the container named p_container_name.
	void _add_flat(const String &p_container_name, const String &p_key, const Variant &p_value) const;
	// The name in the file of the container at p_path: its segments joined with "/".
	virtual String _get_container_name(const PackedStringArray &p_path) const;
	// The segments of a container name in the file: split at "/".
	virtual Vector<String> _split_container_name(const String &p_name) const { return p_name.split("/"); }
	// True if the tree was built, so the given node is a container of it.
	bool _is_container(const Variant &p_node) const;

	// Calls _add_flat() for each value (and once with an empty key for an empty container).
	virtual void _build_flat() const {}
	// Writes the whole tree: p_names[i] is a container name, p_values[i] its values (empty: an empty container).
	virtual void _write_flat(const Vector<String> &p_names, const Vector<Dictionary> &p_values) {}

	virtual Variant _get_root() const override;
	virtual NodeKind _get_kind(const Variant &p_node) const override;
	virtual void _commit() override;

	// set_container() of a Dictionary / an Array: through the edits of the format, which keep its text.
	Error _set_named(const PackedStringArray &p_path, const Dictionary &p_data, const PackedInt32Array &p_origin);
	Error _set_list(const PackedStringArray &p_path, const Array &p_data, const PackedInt32Array &p_origin);
	Error _set_child(const PackedStringArray &p_path, const Variant &p_value, NodeKind p_old_kind);
	Error _add_child(const PackedStringArray &p_path, const String &p_key, const Variant &p_value);

public:
	virtual void setup(const Ref<Resource> &p_resource) override;
	virtual Error add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) override;
	virtual Error set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin = PackedInt32Array()) override;
};

// INI: sections are containers, their keys values. "[MyItems/0]" is item 0 of the list MyItems; the keys before
// the first section are top-level values. Values keep their Variant type. A section whose group (the prefix before the
// first separator, INIRecordReader::get_section_table(), #728) ends at a "." is split at "." ("[Audiobus.Master]" is the row
// Master of Audiobus, #729); its name in the file is kept, and a new section in such a group is joined with ".".
// While the INI keeps its parsed text, values, keys, sections and list items are edited in that text line by line
// (the edits of the former INI dock, #424): comments, blank lines and formatting stay; so they do when a key, a
// section or a list item is moved (#578): the comment lines directly above a key or a header move with it. An edit
// that cannot be done in the text, and an INI without kept text, write the whole file (and set the notice). Keys with
// `=`, a leading `#` or a line break and section names with a line break are refused (ERR_INVALID_DATA): they would
// not read back as written.
class INITreeAdapter : public FlatDataTreeAdapter {
	GDCLASS(INITreeAdapter, FlatDataTreeAdapter);

	enum INITextChange {
		INI_TEXT_SET_VALUE,
		INI_TEXT_RENAME_KEY,
		INI_TEXT_REMOVE_KEY,
		INI_TEXT_ADD_KEY,
		INI_TEXT_ADD_SECTION,
		INI_TEXT_RENAME_SECTION,
		INI_TEXT_REMOVE_SECTION,
		INI_TEXT_REMOVE_ITEM,
	};

	// Edits the kept text of section p_section and parses it again; false (nothing done) when the INI has no kept
	// text or the text has no such line.
	bool _edit_text(INITextChange p_change, const String &p_section, const String &p_key, const String &p_to, const Variant &p_value);
	// True if p_path is a container under a named container (not a list item): its section can be edited as text.
	bool _is_named_section(const PackedStringArray &p_path) const;
	// True if the INI keeps text that parsed without an error.
	bool _has_kept_text() const;
	// Sets the notice when an edit that succeeded (p_error) could not keep the text that p_had_text says was kept.
	void _note_lost_text(bool p_had_text, Error p_error = OK);
	// Moves the node at p_path to p_index among its siblings in the kept text, after checking that the new text reads as
	// the moved tree. False (nothing done) when it cannot; true also when the node already is at p_index.
	bool _move_text(const PackedStringArray &p_path, int p_index);

	mutable HashMap<String, String> section_names; // join_path() of a "." section -> its name in the file.
	mutable HashSet<String> dot_groups; // The groups whose sections are split at ".".

protected:
	virtual String _get_container_name(const PackedStringArray &p_path) const override;
	virtual Vector<String> _split_container_name(const String &p_name) const override;
	virtual void _build_flat() const override;
	virtual void _write_flat(const Vector<String> &p_names, const Vector<Dictionary> &p_values) override;
	virtual void _decorate(Entry &r_entry, int p_depth) const override;

public:
	// "[This/Is/A] Test".
	virtual String format_path(const PackedStringArray &p_path) const override;
	virtual Error set_value(const PackedStringArray &p_path, const Variant &p_value) override;
	virtual Error add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) override;
	// New keys of a record go after the key of the previous column the section has (#729).
	virtual Error set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin = PackedInt32Array()) override;
	virtual Error add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) override;
	virtual Error rename(const PackedStringArray &p_path, const String &p_key) override;
	virtual Error remove(const PackedStringArray &p_path) override;
	virtual Error move(const PackedStringArray &p_path, int p_index) override;
};

// CFG: one flat Dictionary of keys to Variant values, no sections. Edits write the whole file (it has no comments
// to keep).
class CFGTreeAdapter : public DataTreeAdapter {
	GDCLASS(CFGTreeAdapter, DataTreeAdapter);

protected:
	virtual Variant _get_root() const override;
	virtual void _commit() override;
};

// CSV in path form (header Path,Key,Value): one row per value, Path is the container ("This/Is/A", empty at the
// top level). A row with a Path and no Key keeps an empty container. Values are text.
class CSVTreeAdapter : public FlatDataTreeAdapter {
	GDCLASS(CSVTreeAdapter, FlatDataTreeAdapter);

	mutable HashMap<String, int> value_rows; // join_path() of a value -> its row.

	int _get_row(const PackedStringArray &p_path) const;

protected:
	virtual void _build_flat() const override;
	virtual void _write_flat(const Vector<String> &p_names, const Vector<Dictionary> &p_values) override;

public:
	// True if p_csv has the header Path,Key,Value.
	static bool is_path_form(const Ref<CSV> &p_csv);

	// "This/Is/A,Test".
	virtual String format_path(const PackedStringArray &p_path) const override;
	virtual PackedInt32Array get_value_types(const PackedStringArray &p_path) const override;
	virtual Error set_value(const PackedStringArray &p_path, const Variant &p_value) override;
	virtual Error add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) override;
	virtual Error remove(const PackedStringArray &p_path) override;
};

// XML: the root element is the only top-level node. Attributes ("@name") are values, so is an element with only
// text. A list (segments "0" .. "n-1") is an element without attributes and text whose child elements all share
// one tag (is_list_element()); otherwise children are named by tag, repeated tags as "Tag[1]", "Tag[2]". The text
// of an element with child elements is the value "#text". Values are text.
class XMLTreeAdapter : public DataTreeAdapter {
	GDCLASS(XMLTreeAdapter, DataTreeAdapter);

	struct Child {
		String segment;
		Variant node;
		int position = -1; // Index in the element's children Array (elements), or in its attributes.
	};

	Ref<DataTableSchema> schema;
	mutable bool schemas_dirty = true;
	mutable HashMap<const void *, Ref<DataTableSchema>> element_schemas; // Element Dictionary::id() -> its schema.

	void _resource_changed() { schemas_dirty = true; }
	void _map_schemas(const Dictionary &p_element, const Ref<DataTableSchema> &p_schema) const;
	// is_list_element() with the schema of p_element.
	bool _is_list(const Dictionary &p_element) const;
	void _collect(const Variant &p_node, LocalVector<Child> &r_children) const;
	static String _get_item_tag(const Dictionary &p_element);
	bool _locate(const PackedStringArray &p_path, Variant &r_parent, Child &r_child) const;
	Ref<XMLElement> _view(const Dictionary &p_element) const;
	virtual bool _reads_as_edited(const String &p_text) const override;
	// The record of an element (its attributes and text-only children), or its text.
	Variant _get_item_data(const Variant &p_node) const;
	// The path of the container that p_path shows: the document (the empty path) shows its root element (#729).
	PackedStringArray _container_path(const PackedStringArray &p_path) const;

protected:
	virtual Variant _get_root() const override;
	virtual NodeKind _get_kind(const Variant &p_node) const override;
	virtual int _get_child_count(const Variant &p_node) const override;
	virtual void _get_children(const Variant &p_node, int p_depth, int p_from, int p_end, LocalVector<Entry> &r_entries) const override;
	virtual bool _get_child(const Variant &p_node, const String &p_segment, Variant &r_child) const override;
	virtual Variant _get_node_value(const Variant &p_node) const override;
	virtual void _decorate(Entry &r_entry, int p_depth) const override;

public:
	// True if p_element is a list: no attributes, no text, and its child elements all share one tag. Then, in this
	// order: p_schema (the schema of p_element, as XML validation maps it) decides when it has a field for the tag
	// (type ARRAY: a list, any other type: named); else two or more children are a list; else one child is a list
	// when the element's tag is its plural (`<units><unit/></units>`: tag + "s", tag + "es", "y" -> "ies";
	// case-insensitive). So a list keeps its paths ("units/0") down to one item, and `<A><Test>42</Test></A>`
	// stays a named element.
	static bool is_list_element(const Dictionary &p_element, const Ref<DataTableSchema> &p_schema = Ref<DataTableSchema>());

	// The schema that decides lists (see is_list_element()). setup() takes the schema listed for the file
	// (project setting filesystem/data_tables/schema_files).
	void set_schema(const Ref<DataTableSchema> &p_schema);
	Ref<DataTableSchema> get_schema() const { return schema; }
	virtual void setup(const Ref<Resource> &p_resource) override;

	// "This/Is/A/@Test".
	virtual String format_path(const PackedStringArray &p_path) const override;
	virtual PackedInt32Array get_value_types(const PackedStringArray &p_path) const override;
	virtual Variant get_container(const PackedStringArray &p_path) const override;
	virtual Error set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin = PackedInt32Array()) override;
	virtual Error set_value(const PackedStringArray &p_path, const Variant &p_value) override;
	virtual Error add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) override;
	virtual Error add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) override;
	virtual Error rename(const PackedStringArray &p_path, const String &p_key) override;
	virtual Error remove(const PackedStringArray &p_path) override;
	virtual Error move(const PackedStringArray &p_path, int p_index) override;
};
