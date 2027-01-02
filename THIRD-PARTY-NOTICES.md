# Third-party notices

The source in this repository is under the GNU Affero General Public License, version 3 (see `LICENSE`), and contains no third-party code.

A built plugin does contain some. It links the JUCE framework, which CMake fetches at build time (version 9.0.7, commit `ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a`), and JUCE carries code from other projects. Whoever distributes a binary has to pass on the notices below together with the full licence texts, which are in the JUCE source tree at the paths given.

## JUCE

JUCE 9, © Raw Material Software Limited, is used here under the GNU Affero General Public License, version 3. (The alternative is a commercial licence from its makers.) A plugin built from this repository is distributed under the AGPL-3.0 as a whole: with that licence's text, and with the complete matching source, which is this repository plus JUCE at the commit above.

## Code inside the JUCE modules the plugin links

Taken from JUCE's own inventory, `JUCE.spdx.json`. Paths are below `modules/` in the JUCE tree.

| Component | Version | Licence | From | Path |
|---|---|---|---|---|
| VST3 SDK | 3.8.0 | MIT | Steinberg Media Technologies GmbH | `juce_audio_processors_headless/format_types/VST3_SDK` |
| AudioUnitSDK | 1.1.0 | Apache-2.0 | Apple Inc. | `juce_audio_plugin_client/AU/AudioUnitSDK` |
| PreSonus extension headers | n/a | Public domain | PreSonus Software Ltd. | `juce_audio_processors_headless/format_types/pslextensions` |
| zlib | 1.3.2 | Zlib | Jean-loup Gailly and Mark Adler | `juce_core/zip/zlib` |
| HarfBuzz | 15.0.0 | MIT (modern variant) | HarfBuzz Project | `juce_graphics/fonts/harfbuzz` |
| SheenBidi | 2.9.0 | Apache-2.0 | Muhammad Tayyab Akram | `juce_graphics/unicode/sheenbidi` |
| LunaSVG | 3.5.0 | MIT | Samuel Ugochukwu | `juce_graphics/drawables/lunasvg` |
| PlutoVG | 1.3.2 | MIT | Samuel Ugochukwu | `juce_graphics/drawables/lunasvg/plutovg` |
| libpng | 1.6.58 | libpng-2.0 | The PNG Reference Library Authors | `juce_graphics/image_formats/pnglib` |
| jpeglib | 10.0 | IJG | Independent JPEG Group | `juce_graphics/image_formats/jpglib` |
| libwebp | 1.6.0 | BSD-3-Clause | Google LLC | `juce_graphics/image_formats/libwebp` |
| FLAC | 1.5.0 | BSD-3-Clause | Xiph.Org Foundation | `juce_audio_formats/codecs/flac` |
| libogg | 1.3.6 | BSD-3-Clause | Xiph.Org Foundation | `juce_audio_formats/codecs/ogg` |
| libvorbis | 1.3.7 | BSD-3-Clause | Xiph.Org Foundation | `juce_audio_formats/codecs/vorbis` |
| Opus | 1.6.1 | BSD-3-Clause | Xiph.Org Foundation | `juce_audio_formats/codecs/opus/opus` |
| opusfile | 0.12-59-g6dfd29e | BSD-3-Clause | Xiph.Org Foundation | `juce_audio_formats/codecs/opus/opusfile` |
| libopusenc | 0.3 | BSD-3-Clause | Xiph.Org Foundation | `juce_audio_formats/codecs/opus/libopusenc` |

This software is based in part on the work of the Independent JPEG Group.

The same modules also hold code that is not part of a macOS build of an Audio Unit and a VST3: Oboe (Android audio), the ASIO SDK (Windows audio), the AAX SDK and the LV2 libraries (plugin formats this project does not build), and JUCE's web-view script (the web browser component is switched off).

## Tools

The reference tables in `spice/ref/` were produced by running ngspice on the netlists in `spice/`. ngspice itself is not part of the repository or of a built plugin.

## Trademarks

VST is a registered trademark of Steinberg Media Technologies GmbH. Mac and macOS are trademarks of Apple Inc., registered in the U.S. and other countries and regions. Moog, Minimoog and Minimoog Model D are trademarks of their owner (inMusic MMI Acquisition LLC on the registers). Sequential and Prophet are trademarks of their owner. KORG is a trademark of KORG Inc. Yamaha and Casio are trademarks of their owners. Alesis is a trademark of its owner (inMusic). UREI and 1176LN are trademarks of their owners. Maestro is a trademark of its owner. Buchla may be a trademark of its owner. Ursa Major and Space Station may be trademarks of their owners. Roland and JUNO-106 are trademarks of Roland Corporation.
