# Truely's Godot Engine (based on Godot 4.8 RC1)

<p align="center">
  <a href="https://godotengine.org">
    <img src="misc/logo/logo_outlined.svg" width="400" alt="Godot Engine logo">
  </a>
</p>

Hey, welcome to my personal playground for the Godot Engine! 👋

I'm Lars, aka **TruelyMostWanted**. This repository is my own version of Godot: the place where I build the features I always wanted in the engine, without waiting years for proposals and PRs to get merged.

## Why this exists

I've been working with Godot since the 4.0 release in March 2023. Over the years I noticed two things:

- Many features that made it into the engine felt **incomplete** in some way.
- Many features I **expected** to be there simply weren't.

My list kept growing. I once tried the official way myself, with a proposal and a PR, and learned that every change starts a long discussion first. That's how open source works, and that's fine. But it's slow.

So about 3½ years later, in the middle of the AI era, I decided to take it one step further: **turn my ideas into real features myself**, together with [Claude Code](https://claude.com/claude-code).

## Why "Truely"?

I'm still a big fan of Godot, so I didn't want to rename it. The prefix **Truely** just tells you that it's my version.

## What you'll find here

- **The engine:** Godot 4.8 with everything Godot has, plus my features on top. Godot's own API stays as it is, so your projects keep working.
- **[Releases](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/releases):** playtest builds of the editor (standard and .NET) and export templates. Everything below version 1.0.0 is in development and experimental.
- **[Wiki](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki):** a guide for every feature, a class reference for the new APIs (like the Godot docs), and how-tos if you want to build or change the engine yourself.

You're invited to look around, try it out and playtest how far this can be pushed. 🚀

## How to read the version

Every release has a name like this:

`Truely0.3.1-Godot4.8-RC3_d083ce9_windows-x86_64.zip`

- **`Truely0.3.1`**: the version of *my* changes. New features raise the middle number, bug fixes the last one. Everything below `1.0.0` is experimental.
- **`Godot4.8`**: the official Godot version it's built on.
- **`RC3`**: the status of that Godot version, as Godot writes it (`Beta5`, `RC3`; none for stable). When Godot moves on, I pull the update in.
- **`d083ce9`**: the commit the build comes from.
- **`windows-x86_64`**: the platform (`linux-…`, `macos-universal`, `export-templates`, …).
- **`_dotnet`** (optional, at the end): the version with C#. Without it, it's the standard version (GDScript and GDExtension).

In the editor you see both versions: in the About dialog, the window title and the project manager.

## Why I don't accept pull requests

This is a playground for me and AI. The whole idea is to see how far ideas can be turned into real features, and at the same time to tune the AI so it works correctly in a codebase this big.

Honestly, I also don't have the time to review your changes. And if I started taking pull requests, I'd quickly end up as a maintainer with the same long discussions as in the original repository. I'd rather keep developing cozy and watch ideas come to life.

So why is it open source at all? So you can see and follow where I'm going. And for transparency about AI-generated code: you know the saying, trust is good, control is better. 😉

You're still warmly invited: look around, playtest the releases, or [fork it](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/Go-Fork-Yourself) and build your own version.

---

## 2D and 3D cross-platform game engine

**[Godot Engine](https://godotengine.org) is a feature-packed, cross-platform
game engine to create 2D and 3D games from a unified interface.** It provides a
comprehensive set of [common tools](https://godotengine.org/features), so that
users can focus on making games without having to reinvent the wheel. Games can
be exported with one click to a number of platforms, including the major desktop
platforms (Linux, macOS, Windows), mobile platforms (Android, iOS), as well as
Web-based platforms and [consoles](https://godotengine.org/consoles).

## Free, open source and community-driven

Godot is completely free and open source under the very permissive [MIT license](https://godotengine.org/license).
No strings attached, no royalties, nothing. The users' games are theirs, down
to the last line of engine code. Godot's development is fully independent and
community-driven, empowering users to help shape their engine to match their
expectations. It is supported by the [Godot Foundation](https://godot.foundation/)
not-for-profit.

Before being open sourced in [February 2014](https://github.com/godotengine/godot/commit/0b806ee0fc9097fa7bda7ac0109191c9c5e0a1ac),
Godot had been developed by [Juan Linietsky](https://github.com/reduz) and
[Ariel Manzur](https://github.com/punto-) for several years as an in-house
engine, used to publish several work-for-hire titles.

![Screenshot of a 3D scene in the Godot Engine editor](https://raw.githubusercontent.com/godotengine/godot-design/master/screenshots/editor_tps_demo_1920x1080.jpg)

## Getting the engine

### Binary downloads

Official binaries for the Godot editor and the export templates can be found
[on the Godot website](https://godotengine.org/download).

### Compiling from source

To build this fork (truely-godot-engine), see [BUILDING.md](BUILDING.md): prerequisites,
editor, export templates (standard and .NET), running and troubleshooting.

[See the official docs](https://docs.godotengine.org/en/latest/engine_details/development/compiling)
for compilation instructions for every supported platform.

## Community and contributing

Godot is not only an engine but an ever-growing community of users and engine
developers. The main community channels are listed [on the homepage](https://godotengine.org/community).

The best way to get in touch with the core engine developers is to join the
[Godot Contributors Chat](https://chat.godotengine.org).

To get started contributing to the project, see the [contributing guide](CONTRIBUTING.md).
This document also includes guidelines for reporting bugs.

## Documentation and demos

The official documentation is hosted on [Read the Docs](https://docs.godotengine.org).
It is maintained by the Godot community in its own [GitHub repository](https://github.com/godotengine/godot-docs).

The [class reference](https://docs.godotengine.org/en/latest/classes/)
is also accessible from the Godot editor.

We also maintain official demos in their own [GitHub repository](https://github.com/godotengine/godot-demo-projects)
as well as the [Asset Store](https://store.godotengine.org/).

There are also a number of other
[learning resources](https://docs.godotengine.org/en/latest/community/tutorials.html)
provided by the community, such as text and video tutorials, demos, etc.
Consult the [community channels](https://godotengine.org/community)
for more information.

[![Code Triagers Badge](https://www.codetriage.com/godotengine/godot/badges/users.svg)](https://www.codetriage.com/godotengine/godot)
[![Translate on Weblate](https://hosted.weblate.org/widgets/godot-engine/-/godot/svg-badge.svg)](https://hosted.weblate.org/engage/godot-engine/?utm_source=widget)
