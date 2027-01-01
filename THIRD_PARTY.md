# Credits and corresponding source

Mono3DS v0.4.0-preview is maintained by **Pixels inya pocket**. This independent distribution modifies Azahar 2127.1.1 for single-screen layouts, game-state recognition, menu rendering, input, Android storage recovery and handheld presentation. The original copyright notices and licence headers remain with the code.

## Source

The [release tag](https://github.com/pixelsinyapocket/Mono3DS/tree/v0.4.0-preview) contains the build scripts, editable sources and [dependency locations](.gitmodules). Use the recursive clone command in the [README](README.md) to fetch the exact dependency commits, including nested submodules. GitHub’s automatic tarball and ZIP do not fetch these. Version strings, build dates and signatures can differ on a local rebuild.

## Notices

- The emulator builds on [Azahar](https://github.com/azahar-emu/azahar/tree/5f885223e336d9059835cc37255a3999f7dcb042), Citra, Lime3DS and contributions by their respective authors. See [GPLv3](LICENSE.txt) and individual file headers.
- English move names, base types, power and accuracy are derived from the [PokéAPI datasets](https://github.com/PokeAPI/pokeapi/tree/master/data/v2/csv). [Copyright and redistribution terms](licenses/PokeAPI.txt).
- Menu glyphs are derived from [Lato Bold](https://github.com/google/fonts/tree/main/ofl/lato) by Łukasz Dziedzic. [SIL Open Font License 1.1](src/video_core/Lato-OFL.txt).
- The Windows build dynamically loads Qt 6.10.3, copyright The Qt Company Ltd. and other contributors. The Qt libraries can be replaced with compatible builds. See the [LGPLv3](licenses/Qt-LGPL-3.0.txt) and [GPLv3](LICENSE.txt). Matching Qt sources are available from the [Qt 6.10.3 archive](https://download.qt.io/archive/qt/6.10/6.10.3/submodules/) and the Qt repositories for [qtbase](https://github.com/qt/qtbase/tree/v6.10.3), [qtmultimedia](https://github.com/qt/qtmultimedia/tree/v6.10.3) and [qtsvg](https://github.com/qt/qtsvg/tree/v6.10.3).
- Additional code and libraries retain their own licences. See [Android notices](src/android/app/src/main/res/values/licenses.xml), the [external dependencies](externals), [desktop themes](dist/qt_themes) and the licences packaged with the Windows release.

Nintendo, Nintendo 3DS and Pokémon are trademarks of their respective owners. No affiliation or endorsement is implied.

## Nintendo DS backend

The Windows and Android packages use [melonDS DS 1.4.0](https://github.com/JesseTG/melonds-ds/releases/tag/v1.4.0) by JesseTG and contributors, based on melonDS by Arisotura and contributors. [Corresponding source and build files](https://github.com/JesseTG/melonds-ds/tree/f394adbacb5722ee97c1b37c8064da9a25818310) include the [dependency manifest](https://github.com/JesseTG/melonds-ds/blob/f394adbacb5722ee97c1b37c8064da9a25818310/cmake/FetchDependencies.cmake) for [melonDS](https://github.com/JesseTG/melonDS/tree/16f127dbb587a73371827ce79689c5d237c4b59b), libretro-common and others. See the [GPLv3 and dependency notices](src/android/app/src/main/assets/licenses/melondsds-LICENSE.txt), including FreeBIOS. Mono3DS uses the libretro API. Its headers are in the libretro-common submodule.

Upstream input archives, SHA-256

- melondsds_libretro-android-Release.zip — 555568396dd5cf230030e4dd0ff0b0c6ca7118231fe562bc50680fefa7ad8594
- melondsds_libretro-win32-x86_64-Release.zip — f03af0318fee91a83880f438b369a1368fea6b5c1524a09dde849ca8fa68603f
