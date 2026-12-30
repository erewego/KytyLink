# What is in KytyLink from others

KytyLink itself is under the MIT licence (LICENSE). The program that is built from it also contains the work of the people below, whose notices belong beside every
copy that is handed on. The build puts this file, LICENSE and Roboto-LICENSE.txt there.

| What | By | Licence | What for |
|---|---|---|---|
| [PyroWave](https://github.com/Themaister/pyrowave) and its base [Granite](https://github.com/Themaister/Granite) | Hans-Kristian Arntzen | MIT | codes and unpacks the pictures; a library of its own beside the program. Changed in three places, which `cmake/pyrowave.cmake` shows |
| [libsodium](https://libsodium.org) 1.0.23 | Frank Denis | ISC | encrypts all that goes over the network |
| [SDL](https://libsdl.org) 3.4.22 | Sam Lantinga and others | Zlib | window, pads, sound |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.9b | Omar Cornut | MIT | makes the triangles of the pages |
| [OpenXR](https://github.com/KhronosGroup/OpenXR-SDK) 1.1.63: headers and loader | The Khronos Group | Apache 2.0; parts of it MIT as well | finds the headset |
| [JsonCpp](https://github.com/open-source-parsers/jsoncpp), in OpenXR's loader | Baptiste Lepilleur and the JsonCpp authors | public domain or MIT, here MIT | |
| On Android, in OpenXR's loader: [jnipp](https://github.com/mitchdowd/jnipp) and [android-jni-wrappers](https://gitlab.freedesktop.org/monado/utilities/android-jni-wrappers) | Mitchell Dowd; Collabora, Ltd. | MIT; Boost 1.0 | asks for the headset's software |
| Roboto Medium 2.001 | Christian Robertson, Google | Apache 2.0 | the pages' letters |
| [volk](https://github.com/zeux/volk) | Arseny Kapoulkine | MIT | finds Vulkan's functions |
| [Vulkan headers](https://github.com/KhronosGroup/Vulkan-Headers) | The Khronos Group | MIT or Apache 2.0, here MIT | |

**The code of the menu's picture** (`protocol/overlayCode.h`) is ours, but three of its steps are those of the [QOI format](https://qoiformat.org) by Dominic Szablewski:
the table of pixels that were there before, the small difference in two bits a colour, and the larger one that follows green. Thank you.

**The fine haptics on a Steam Controller's grips** (`app/pads/gripStream.*` and `gripSounds.*`) are our code after facts that others have found: the two reports by FamBoy32-dev in
[LiveHaptics](https://github.com/FamBoy32-dev/steam-controller-live-haptics); rates, level, drift, how to switch it on and off, and that it is best written by a second way to the controller and
from a thread of its own, by iafx in [RenHDrum's issue 5](https://github.com/trzz1214/RenHDrum/issues/5); put together by trzz1214 in
[RenHDrum's research](https://github.com/trzz1214/RenHDrum/blob/main/docs/research/08-steam-controller-haptics.md). Nothing of theirs is in the program. Thank you.
Their samples are coded as the ITU's recommendation [G.711](https://www.itu.int/rec/T-REC-G.711) says (mu-law), and their level is set by the high shelf of Robert Bristow-Johnson's
[Audio EQ Cookbook](https://www.w3.org/TR/audio-eq-cookbook/). Both are formulas, and the code is ours.

**The controllers' models in a headset** come from the headset's own software while the app runs, and none is in the program. They are read by our own code (`app/headset/glbReader.*`, `json.*`) after
Khronos' specification of [glTF 2.0](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html); their pictures in PNG and JPEG are unpacked by SDL, with the stb_image that is in it.

**The connection's beginning** follows the specification of the [Noise protocol](https://noiseprotocol.org) by Trevor Perrin, which is in the public domain. The values that the
tests compare with are from [cacophony](https://github.com/haskell-cryptography/cacophony), in the public domain too. They are not in the program.

**Pairing by a code** follows CPace as Michel Abdalla, Björn Haase and Julia Hesse have written it down for the CFRG
([draft-irtf-cfrg-cpace](https://datatracker.ietf.org/doc/draft-irtf-cfrg-cpace/), version 21). The code is ours; the values that the tests compare with are the draft's.

Not in this repository and not in the program: anything of the emulator Kyty, and anything of a game.

## MIT

    PyroWave: Copyright (c) 2025 Hans-Kristian Arntzen
    Granite: Copyright (c) 2017-2026 Hans-Kristian Arntzen
    Dear ImGui: Copyright (c) 2014-2026 Omar Cornut
    volk: Copyright (c) 2018-2026 Arseny Kapoulkine
    Vulkan headers: Copyright 2015-2026 The Khronos Group Inc.
    JsonCpp: Copyright (c) 2007-2010 Baptiste Lepilleur and The JsonCpp Authors
    jnipp: Copyright (c) 2016 Mitchell Dowd
    stb (in Dear ImGui and in SDL): Copyright (c) 2017 Sean Barrett
    In SDL, on Linux only:
      names of keys: Copyright (C) 2003-2006,2008 Jamey Sharp, Josh Triplett; Copyright (c) 2009 Red Hat, Inc.;
        Copyright 1990-1992,1999,2000,2004,2009,2010 Oracle and/or its affiliates. All rights reserved.
      facts about screens, and where the user's folders are: Copyright (c) 2007 Red Hat, Inc.
      Wayland's protocols: Copyright (c) 2008-2013 Kristian Hoegsberg; 2010-2013 Intel Corporation; 2012-2024 Collabora, Ltd.; 2013 Jasper St. Pierre;
        2013 Rafael Antognolli; 2014 Jonas Aadahl; 2014 Stephen "Lyude" Chandler Paul; 2015-2016 Jan Arne Petersen; 2015-2025 Red Hat, Inc.;
        2015-2017 Samsung Electronics Co., Ltd; 2018 Purism SPC; 2018, 2023 Simon Ser; 2018 The Chromium Authors; 2019 Erwin Burema; 2019 Sebastian Wick;
        2020 Aleix Pol Gonzalez; 2020 AMD; 2020, 2023 Carlos Garnacho; 2022 Kenny Levinsen; 2023-2024 Matthias Klumpp; 2023 Joshua Ashton for Valve Software;
        2023-2024 Xaver Hugl; 2024 David Edmundson; 2024 Neal Gompa; 2024 Vlad Zahorodnii

    Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in
    the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
    the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice (including the next paragraph) shall be included in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
    FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
    IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## libsodium (ISC)

    Copyright (c) 2013-2026 Frank Denis

    Permission to use, copy, modify, and/or distribute this software for any purpose with or without fee is hereby granted, provided that the above copyright notice
    and this permission notice appear in all copies.

    THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND
    FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF
    USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF
    THIS SOFTWARE.

### In libsodium: SHA-256 (BSD, two clauses)

    Copyright 2005,2007,2009 Colin Percival. All rights reserved.

    Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or
       other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
    OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
    INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
    PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
    OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## SDL (Zlib)

    Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>
    Turning pictures: Copyright (C) 2001-2011 Andreas Schiffler

    This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held liable for any damages arising from the use of
    this software.

    Permission is granted to anyone to use this software for any purpose, including commercial applications, and to alter it and redistribute it freely, subject to
    the following restrictions:

    1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software. If you use this software in a product, an
       acknowledgment in the product documentation would be appreciated but is not required.
    2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original software.
    3. This notice may not be removed or altered from any source distribution.

### In SDL: hidapi and yuv2rgb (BSD, three clauses)

    hidapi: Copyright (c) 2010, Alan Ott, Signal 11 Software. All rights reserved.
    yuv2rgb: Copyright (c) 2016, Adrien Descamps. All rights reserved.

    Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

    * Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or
      other materials provided with the distribution.
    * Neither the name of Signal 11 Software, nor of yuv2rgb, nor the names of its contributors may be used to endorse or promote products derived from this
      software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
    WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY
    DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF
    USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
    NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

### In SDL: its mathematics

    Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.

    Developed at SunPro, a Sun Microsystems, Inc. business. Permission to use, copy, modify, and distribute this software is freely granted, provided that this
    notice is preserved.

### In SDL, on Linux only: the settings of an X desktop

    Copyright (c) 2001, 2007 Red Hat, Inc.
    Copyright 2024 Igalia S.L.

    Permission to use, copy, modify, distribute, and sell this software and its documentation for any purpose is hereby granted without fee, provided that the above
    copyright notice appear in all copies and that both that copyright notice and this permission notice appear in supporting documentation, and that the name of
    Red Hat not be used in advertising or publicity pertaining to distribution of the software without specific, written prior permission. Red Hat makes no
    representations about the suitability of this software for any purpose. It is provided "as is" without express or implied warranty.

    RED HAT DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS, IN NO EVENT SHALL RED HAT BE
    LIABLE FOR ANY SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF
    CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

## OpenXR (Apache 2.0)

    Copyright (c) 2017-2026 The Khronos Group Inc.
    Copyright (c) 2017-2019 Valve Corporation
    Copyright (c) 2017-2019 LunarG, Inc.
    Copyright (c) 2019-2021 Collabora, Ltd.

The licence is the one in Roboto-LICENSE.txt: the text of Apache 2.0 is the same for all.

## android-jni-wrappers (Boost Software License 1.0), on Android only

    Copyright 2020-2021, Collabora, Ltd.

    Permission is hereby granted, free of charge, to any person or organization obtaining a copy of the software and accompanying documentation covered by this
    license (the "Software") to use, reproduce, display, distribute, execute, and transmit the Software, and to prepare derivative works of the Software, and to
    permit third-parties to whom the Software is furnished to do so, all subject to the following:

    The copyright notices in the Software and this entire statement, including the above license grant, this restriction and the following disclaimer, must be
    included in all copies of the Software, in whole or in part, and all derivative works of the Software, unless such copies or derivative works are solely in the
    form of machine-executable object code generated by a source language processor.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
    PARTICULAR PURPOSE, TITLE AND NON-INFRINGEMENT. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR ANYONE DISTRIBUTING THE SOFTWARE BE LIABLE FOR ANY DAMAGES OR OTHER
    LIABILITY, WHETHER IN CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## The compilers' own libraries

The packages have the C++ library of the compiler built in: on Android LLVM's (Apache 2.0 with LLVM's exceptions), on Linux GNU's (GPL 3 with the GCC Runtime Library
Exception), on Windows Microsoft's with its C library (the licence of Visual Studio). All three let a program that was built with them be handed on without conditions of theirs.

## What starts the AppImage

The `.AppImage` for Linux begins with [type2-runtime](https://github.com/AppImage/type2-runtime), release 20251108, unchanged: a small program of its own that opens the rest of the file.
MIT, Copyright (c) 2004-23 probonopd; the text is the one above. In it are libfuse (LGPL 2.1), squashfuse (BSD, two clauses), musl and mimalloc (MIT), zlib (Zlib) and zstd (BSD, three
clauses); that repository has their sources and how it is built. The `.tar.gz` has none of it.

## Roboto (Apache 2.0)

    Copyright 2011 Google Inc. All Rights Reserved. Designed by Christian Robertson. Roboto is a trademark of Google.

The licence is in Roboto-LICENSE.txt (in the repository: app/ui/Roboto-LICENSE.txt).
