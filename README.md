# Mono3DS

**A controller-first Nintendo 3DS emulator for one screen.** Developed by **Pixels inya pocket** for Android ARM64 and Windows x64.

**[Download for Android](https://github.com/pixelsinyapocket/Mono3DS/releases/download/v0.2.4-alpha/Mono3DS-v0.2.4-alpha-Android-arm64.apk)** (ARM64) · **[Download for Windows](https://github.com/pixelsinyapocket/Mono3DS/releases/download/v0.2.4-alpha/Mono3DS-v0.2.4-alpha-Windows-x64.zip)** (x64 portable)

[Release notes](https://github.com/pixelsinyapocket/Mono3DS/releases/tag/v0.2.4-alpha) · [Report a bug or request a feature](https://github.com/pixelsinyapocket/Mono3DS/issues/new/choose) · [Build from source](#build-from-source)

Mono3DS is an independent fork of [Azahar](https://github.com/azahar-emu/azahar). It is unaffiliated with Azahar, Nintendo, Game Freak and The Pokémon Company.

## How it works

The main image stays in place during exploration and battle. On supported builds of Pokémon Y and Pokémon Alpha Sapphire, Mono3DS recognises game states and brings up controls when needed.

- Open the pause menu with **X**. Use the **D-pad** or **left stick** to choose, **A** to confirm and **B** to return.
- Battle actions and moves use a compact menu with live move names, types and PP. Bag and party selection overlay the battle and appear in a centred overlay when opened from the overworld pause menu.
- Assign **Swap Screens** to reach the original controls manually, or use **F9** on Windows. On Android with Vulkan, assign **Mono3DS touch cursor** and map the right stick to C-Stick.
- On Android, **Overlay Options → Virtual Controller** defaults to Auto. A physical controller hides the on-screen buttons while the touch surface stays active.

## Compatibility

| Platform | Alpha status |
| --- | --- |
| Android 10+ ARM64 | Pokémon Y was physically playtested on the AYANEO Pocket AIR Mini in landscape with Vulkan. This is the reference configuration. |
| Windows x64 | Portable desktop release with automatic Xbox-compatible controller mapping. |

Automatic menus target specific unpatched builds of Pokémon Y (`0004000000055E00`) and Pokémon Alpha Sapphire (`000400000011C500`). The [profile](src/core/frontend/mono_profile.h) also checks the executable fingerprint. Other revisions, patched games, languages and later events may behave differently. Native labels are English. Other games can use the emulator layouts and manual controls without any promise of automation.

Alpha Sapphire’s native pause menu currently covers the early five-option layout. Use the original controls for other layouts and AreaNav. Battle transitions may temporarily slow down. Keep backups of your saves.

## Install

Download the asset for your platform from [Releases](https://github.com/pixelsinyapocket/Mono3DS/releases) and compare its SHA-256 hash with **SHA256SUMS.txt**. In PowerShell, use `Get-FileHash .\filename -Algorithm SHA256`. Supply your own lawfully obtained game files. No games, firmware or console keys are included.

### Android ARM64

1. **Early testers:** the public signing key differs from the development key. Back up your entire emulator user directory and verify your backup before uninstalling the development app. Android cannot install the public APK over that build. A fresh install may require remapping controls and granting permissions again.
2. Open the APK and allow installation from your chosen file manager if prompted. Choose a dedicated writable user directory, separate from other emulators, and select your games folder.
3. The direct-storage build requests broad file access for emulator data. Grant it only if you trust the app. Start in landscape with **Mono3DS (Experimental)**, stereo off, Vulkan and 1× resolution.

### Windows x64

Extract the whole ZIP to a short, writable folder such as `C:\Mono3DS`. Long paths can prevent Windows from creating save directories. When moving an installation, move the entire folder with Mono3DS closed. Keep the empty **user** folder, plugins and DLLs beside **Mono3DS.exe**. Run the executable and open your game. Select **Mono3DS (Experimental)** in the screen layouts and turn stereoscopic 3D off. Back up **user** before replacing a portable installation.

## Build from source

Use Git with recursive submodules. GitHub’s automatic source ZIP omits the dependency checkouts. Use a short path without spaces on Windows.

~~~sh
git clone --branch v0.2.4-alpha --recurse-submodules https://github.com/pixelsinyapocket/Mono3DS.git
cd Mono3DS
~~~

For an existing checkout, run `git submodule update --init --recursive` after checking out the tag.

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
