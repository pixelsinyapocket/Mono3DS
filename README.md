# Mono3DS

**One screen. No routine manual switching.**

Mono3DS is an independent, open-source Nintendo DS and Nintendo 3DS emulator for handhelds and PCs by [Pixels inya pocket](https://www.youtube.com/channel/UCplJuNEomItigpReYohKoiQ). It builds on Azahar and melonDS DS. It is unaffiliated with their maintainers, Nintendo, Game Freak or The Pokémon Company.

## Public preview · v0.4.0-preview

**[Download Windows x64](https://github.com/pixelsinyapocket/Mono3DS/releases/download/v0.4.0-preview/Mono3DS-v0.4.0-preview-Windows-x64.zip)** · **[Download Android ARM64](https://github.com/pixelsinyapocket/Mono3DS/releases/download/v0.4.0-preview/Mono3DS-v0.4.0-preview-Android-arm64.apk)**

[Checksums](https://github.com/pixelsinyapocket/Mono3DS/releases/download/v0.4.0-preview/SHA256SUMS.txt) · [Release notes](https://github.com/pixelsinyapocket/Mono3DS/releases/tag/v0.4.0-preview) · [Report an issue](https://github.com/pixelsinyapocket/Mono3DS/issues/new/choose) · [Build from source](#build-from-source)

This is an early preview. Keep backups of in-game saves. Some scenes still need both original screens or manual recovery.

## How it plays

Automatic presentation keeps the active screen prominent. Recognised interactions can use controller-driven menus or the complete original touch interface. Both screens remain available when the game needs them or the layout is uncertain. Emulation compatibility and single-screen enhancements are separate.

| Games | Preview coverage |
| --- | --- |
| Pokémon Y and Alpha Sapphire | Enhanced 3DS menus, live moves and PP, contextual Bag and party screens on recognised revisions. AreaNav minimap is experimental. |
| Pokémon Sun | Experimental battle and move menus, prompts and original interfaces. Some transitions still fall back. |
| Pokémon Platinum | Experimental single-screen DS play. Windows has native battle actions with original moves and party overlays. Android uses original DS battle controls. |
| Pokémon HeartGold, White and White 2 | Partial DS recognition. Introductory and battle coverage varies by title. |
| Ocarina of Time 3D | Experimental 3DS presentation with original interfaces. |
| Other games and revisions | General layouts. No verified dedicated support for Pokémon X, Omega Ruby or the other Alola games. |

[External presentation profiles](profiles/README.md) adjust compatible 3DS layouts. They do not add new game logic.

## Controls

- **L3** toggles the original touch interface. Configurable hold mode is available for 3DS. **R3** opens the emulator menu.
- Use the right stick for the virtual cursor when available. Press or hold **RB** for 3DS touch or drag, or **RT** for DS. Existing mappings can take priority.
- On Windows, use **Tab** to reveal the DS touchscreen and **Esc** for DS options. Use **F12** for the 3DS quick menu. Android Back opens in-game options.

## Install

Download the package and compare its SHA-256 hash with the checksums above. In PowerShell use `Get-FileHash .\filename -Algorithm SHA256`. Supply your own lawfully obtained, compatible games. No games, Nintendo firmware dumps or console keys are included.

**Windows x64** — Extract the entire ZIP to a short writable path such as `C:\Mono3DS`. Keep the empty **user** directory, DLLs and plugins next to **Mono3DS.exe**. Back up the whole user directory before upgrading. Open your game or add a library directory. Keep DS filenames unique because DS saves use the filename under `user/nds`.

**Android ARM64** — Open the APK and allow installation from your file manager if prompted. Update a compatible release installation in place. If Android rejects the signature, stop and back up your data before making changes. Do not uninstall to troubleshoot. Keep the existing user directory or choose a dedicated writable folder and grant access. Choose a game folder containing your DS and 3DS files, then refresh the library. DS saves are private to this app. A separate DS test app does not share them.

For 3DS single-screen play, select **Mono3DS (Experimental)** with stereo off. Daijishō player integration is not verified. Launch from the Mono3DS library.

## Build from source

Use Git with recursive submodules. GitHub’s automatic source ZIP omits the dependency checkouts. Use a short path without spaces on Windows.

~~~sh
git clone --branch v0.4.0-preview --recurse-submodules https://github.com/pixelsinyapocket/Mono3DS.git
cd Mono3DS
~~~

For an existing checkout, run `git submodule update --init --recursive` after checking out the tag.

**DS backend** — Use the [melonDS DS 1.4.0 release](https://github.com/JesseTG/melonds-ds/releases/tag/v1.4.0). Check the archive digests in [third-party notices](THIRD_PARTY.md). For Windows, place the win32-x86_64 Release archive's `melondsds_libretro.dll` beside the executable. For Android, **before configuring CMake**, copy the Android Release archive's ARM64 `melondsds_libretro_android.so` to `src/android/app/src/main/jniLibs/arm64-v8a/libmelondsds.so`. Include the upstream licence bundle when distributing either library.

**Android** uses JDK 17 or a compatible newer JDK, Android SDK 37.0, build tools 35.0.0, NDK 27.3.13750724 and SDK CMake 3.31.6. Set `ANDROID_HOME` to the SDK. From `src/android` run `gradlew.bat :app:assembleVanillaRelease` on Windows or `./gradlew :app:assembleVanillaRelease` on Unix. Find the APK in `app/build/outputs/apk/vanilla/release/`. Local builds use a development key unless you supply your own signing configuration.

**Windows** uses the Visual Studio x64 developer prompt, MSVC with Desktop development for C++, Windows SDK, CMake, Ninja, Python and 7-Zip. Qt 6.10.3 is fetched by CMake. From the repository root run

~~~bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_FFMPEG=OFF -DENABLE_TESTS=OFF -DENABLE_QT_TRANSLATION=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build --target citra_meta
~~~

The current Windows development build produces `build/bin/Release/Mono3DS.exe`. The portable package includes the runtime files, licences and an empty **user** directory.

## Feedback and credits

Use the [issue forms](https://github.com/pixelsinyapocket/Mono3DS/issues/new/choose) for Mono3DS bugs and feature requests. Include the platform, release and steps to reproduce. Never upload games, saves, system files, keys or unredacted personal information.

Based on [Azahar 2127.1.1](https://github.com/azahar-emu/azahar/tree/5f885223e336d9059835cc37255a3999f7dcb042), building on Citra, Lime3DS and their contributors. Mono3DS modifications by **Pixels inya pocket**. Distributed under the [GNU GPL v3](LICENSE.txt), with later versions where stated. Existing notices and separate dependency terms remain in force. See [third-party credits and source](THIRD_PARTY.md).
