# Solve conflicts with a new Godot

First ask **what kind** of conflict it is, then the answer is mostly clear. Never take one side for a whole file. Examples: [trial merge of 4.9-dev1](godot-updates/4.9.md), 54 places.

| Kind | Who wins | Why | Example |
|---|---|---|---|
| **a** Both added something side by side (23) | Both | Nobody disagrees | Godot's list of tile patterns and our `TileMapCells` in `tiles_editor_plugin.cpp` |
| **b** Same purpose, Godot's covers ours (5) | Godot | Less code of our own | The crash at quit in `editor_help.cpp`: Godot's flag covers more places than our guard |
| **c** Godot changed what ours builds on (13) | Godot's structure, our feature moves onto it | The old structure will not come back | The Audio dock edits the layout file now. Our output mode became one more value of that file |
| **d** Two approaches to one thing (4) | The questions below decide | Both work, only one should stay | WAV tags: Godot translates the names while reading, we had one table for reading and writing. Godot's reads, ours only writes |
| **e** Only style, or moved (9) | The place where the code lives now | But carry real changes over by hand | We had moved the sound direction to `audio_speaker_internal.cpp`; two changed lines of math had to follow |

**Trap in kind a:** look at what stands around the lines. Godot put `#ifdef DEBUG_ENABLED` around one line of `register_scene_types.cpp`. "Ours, then theirs" would have freed our 14 servers in debug builds only.

## Kind d: the questions

1. **Who uses it already?** Released API of ours stays. Not released yet: we are free.
2. **Does Godot's cover all our needs?** Yes: it is kind b, ours goes.
3. **Can ours sit on top of Godot's?** Yes: do that, it is kind c. This is the normal case.
4. **Do the names of our API stay?** Methods, signals, settings and numbers keep their names, only the inside changes.
5. **What can move to a file of our own?** The less we keep in Godot's files, the fewer conflicts next time.
6. None of it fits: two solutions side by side only for a time, with a note which one goes.

**Ask the person when**
- a feature of ours would go, or lose something a user sees,
- a released name, number or file format would change,
- both approaches would have to stay for good,
- a test would need another expected value.

Example: Godot's new window event took our number 10. The trial uses 100, because 11 would clash with Godot's next one. It is not released, so it is free now, but it is the person's decision.

## What no conflict shows

| What | How to find it |
|---|---|
| Code that no longer compiles (26 loops, two changed functions) | Trial compile of all files that differ from Godot: 2 minutes |
| A break in release builds only (the frame time in `main.cpp`) | The same trial compile without the debug flags |
| **Godot rebuilt a function and does not know our value** (the output mode was missing when a layout is saved) | For each conflict of kind c, search the whole project for every name of our feature and compare with its neighbours |
| Same number twice, other line count, other order | Read the changed enums and structures; the compiler says nothing |
| **Godot changed how a control behaves that ours only uses** (a `SpinBox` passes the focus on now, our date pickers stayed without it) | Unit tests of the touched areas, and of every control of ours that only stands on `Window`, focus or a changed control of Godot. Choose them by class, not by words in the name: the filter `*Window*` ran 4 of 47 tests here |
| A wrong picture or sound | Play it, above all the change between two skies |

## The order

1. Name the version and get the yes. A new branch, never the real one.
2. Merge the tag. List all conflicts and give each a kind.
3. Solve a, b and e first, then c. Then d with the questions. Note every decision in the list.
4. For each kind c: search for the names of our feature.
5. Trial compile, as an editor and as a release. Repair.
6. Stage in `truely/godot-status.txt`, then commit.
7. Full build, glue, C# packages, unit tests of the features we touched and of those that use a changed control.
8. Play what the list names, then the pipeline for all platforms.
9. Pull request with the list. Red at any point: stop, our own branch is untouched.

After the main branch moved to a new Godot, repairs for the version before go through a branch made from its release tag: [Branches](README.md#branches).
