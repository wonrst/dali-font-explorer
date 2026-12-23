# DALi Font Explorer

Copyright 2026 Bowon Ryu

The project is licensed under the [Apache License, Version 2.0](LICENSE).

## Direct dependencies

The [desktop build](docs/USAGE.md) uses an installed DALi SDK and system
libraries. The repository contains the application source and its tests.
Each dependency retains its own license and copyright notices.

| Component | Use | License information |
| --- | --- | --- |
| DALi Core, Adaptor and UI Foundation | Window, clipboard, controls, vector graphics and rendering | Apache-2.0, with separate notices for third-party components |
| Fontconfig | Font discovery, matching and configuration | Fontconfig license, copyright © 2001, 2003 Keith Packard |
| FreeType | Font faces, metrics, bitmaps, outlines and COLR paint data | [FreeType License or GPLv2](https://freetype.org/license.html) |
| HarfBuzz | Text shaping | MIT-style licenses |
| ICU | Unicode properties, segmentation, normalization and character names | ICU and [Unicode](https://www.unicode.org/license.txt) terms and accompanying data notices for the installed release |

## Unicode Emoji data

The offline [Emoji 18.0 catalog](src/unicode/emoji-data.inc) is derived from the
Unicode Consortium's [UTS #51 data](https://www.unicode.org/Public/18.0.0/emoji/)
and [variation sequences](https://www.unicode.org/Public/18.0.0/ucd/emoji/emoji-variation-sequences.txt).
Copyright © 1991-2026 Unicode, Inc. The [Unicode License v3](data/UNICODE-LICENSE.txt)
applies to this data. The generation script records input checksums and combines
the sequence types, names, qualifications and variation mappings into one table.
The desktop installation includes a copy of the Unicode license.

## SDK components and test tools

The Ubuntu DALi Adaptor uses ThorVG for CanvasView and Ecore/X11 for
windowing and clipboard access. These dependencies vary by SDK build and
display backend. Consult the notices supplied with the versions you distribute,
including any third-party components in the SDK.

The optional tests use locally installed Python, Fontconfig and HarfBuzz
command-line tools. The optional frame tracer uses system EGL and OpenGL ES.

## Fonts and artwork

The application uses locally installed fonts and ICU data at runtime.
The repository includes sample strings and the navigation icons drawn
in [canvas.cpp](src/ui/canvas.cpp). It does not bundle font files or third-party icon packs.
