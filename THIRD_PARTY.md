# Credits and corresponding source

Mono3DS v0.2.3-alpha is maintained by **Pixels inya pocket**. This independent distribution modifies Azahar 2127.1.1 for single-screen layouts, game-state recognition, menu rendering, input, Android storage recovery and handheld presentation. The original copyright notices and licence headers remain with the code.

## Source

The [release tag](https://github.com/pixelsinyapocket/Mono3DS/tree/v0.2.3-alpha) contains the build scripts, editable sources and [dependency locations](.gitmodules). Use the recursive clone command in the [README](README.md) to fetch the exact dependency commits, including nested submodules. GitHub’s automatic tarball and ZIP do not fetch these. The public source groups the development commits into a single fork change. Both binaries use the same application source as development build 8c6c3c7. Version strings, build dates and signatures can differ on a local rebuild.

## Notices

- The emulator builds on [Azahar](https://github.com/azahar-emu/azahar/tree/5f885223e336d9059835cc37255a3999f7dcb042), Citra, Lime3DS and contributions by their respective authors. See [GPLv3](LICENSE.txt) and individual file headers.
- English move names and base types are derived from the [PokéAPI datasets](https://github.com/PokeAPI/pokeapi/tree/master/data/v2/csv). [Copyright and redistribution terms](licenses/PokeAPI.txt).
- Menu glyphs are derived from [Lato Bold](https://github.com/google/fonts/tree/main/ofl/lato) by Łukasz Dziedzic. [SIL Open Font License 1.1](src/video_core/Lato-OFL.txt).
- The Windows build dynamically loads Qt 6.10.3, copyright The Qt Company Ltd. and other contributors. The Qt libraries can be replaced with compatible builds. See the [LGPLv3](licenses/Qt-LGPL-3.0.txt) and [GPLv3](LICENSE.txt). Matching Qt sources are available from the [Qt 6.10.3 archive](https://download.qt.io/archive/qt/6.10/6.10.3/submodules/) and the Qt repositories for [qtbase](https://github.com/qt/qtbase/tree/v6.10.3), [qtmultimedia](https://github.com/qt/qtmultimedia/tree/v6.10.3) and [qtsvg](https://github.com/qt/qtsvg/tree/v6.10.3).
- Additional code and libraries retain their own licences. See [Android notices](src/android/app/src/main/res/values/licenses.xml), the [external dependencies](externals), [desktop themes](dist/qt_themes) and the licences packaged with the Windows release.

Nintendo, Nintendo 3DS and Pokémon are trademarks of their respective owners. No affiliation or endorsement is implied.
