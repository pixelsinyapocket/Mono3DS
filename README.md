# Mono3DS

**Pre-alpha · v0.3.0-alpha**

**A controller-first Nintendo 3DS emulator for one screen.** Developed by **Pixels inya pocket** for Android ARM64 and Windows x64.

**[Download for Android](https://github.com/pixelsinyapocket/Mono3DS/releases/download/v0.3.0-alpha/Mono3DS-v0.3.0-alpha-Android-arm64.apk)** (ARM64) · **[Download for Windows](https://github.com/pixelsinyapocket/Mono3DS/releases/download/v0.3.0-alpha/Mono3DS-v0.3.0-alpha-Windows-x64.zip)** (x64 portable)

[Release notes](https://github.com/pixelsinyapocket/Mono3DS/releases/tag/v0.3.0-alpha) · [Report a bug or request a feature](https://github.com/pixelsinyapocket/Mono3DS/issues/new/choose) · [Build from source](#build-from-source)

Mono3DS is an independent fork of [Azahar](https://github.com/azahar-emu/azahar). It is unaffiliated with Azahar, Nintendo, Game Freak and The Pokémon Company.

## What's in this build

- Use the existing library with a controller, open game properties or choose **Continue Playing** to launch your last game normally. Loading a save state is a separate action.
- Open the emulator quick menu for save states, settings and an optional performance display. Android uses the in-game drawer.
- Set each game's layout to Automatic, Primary only, Overlay or Original dual screen. Adjust overlay position, size, opacity and native menu scale. Automatic mode can retain both screens when the game needs them.
- On supported Pokémon Y and Alpha Sapphire builds, use the native pause and battle menus with live move names, types and PP. Optional move details show base power and accuracy where available. Bag and party screens use compact overlays in battle and centred overlays from the pause menu.
- Alpha Sapphire has an **experimental AreaNav minimap**. Enable it in the game's layout settings in Automatic mode. Use quick-peek for the full touch interface.

## Controller shortcuts

| Action | Default with a compatible controller |
| --- | --- |
| Browse the library | D-pad, A to launch, X for properties, Y for Continue Playing |
| Emulator quick menu | R3 (right stick click), F12 on Windows or Back on Android |
| Quick-peek | Hold L3 (left stick click) |
| Touch and drag while peeking | Move the right stick and hold the button mapped to 3DS R (normally RB) |
| Native Pokémon menus | X to open the pause menu, D-pad or left stick to navigate, A to confirm, B to return |

Existing mappings can take priority. On Android, free L3 and R3 from other assignments to use the defaults, and map the right stick to C-Stick. Choose another **Hold to peek** button in the game's layout settings or assign the quick menu in controller hotkeys. Use **Swap Screens** or Windows **F9** for manual access. On Android, **Overlay Options → Virtual Controller → Auto** hides virtual buttons when a physical controller is available.

## Compatibility

**Full gameplay acceptance of VS0.4–VS0.6 is pending on both platforms.** This prerelease is for community testing. Back up your saves before updating.

| Platform | Verification |
| --- | --- |
| Android 10+ ARM64 | The signed RC1 parity APK was installed on the AYANEO Pocket AIR Mini. Storage access and configuration loading were checked. Pokémon Y gameplay testing was on earlier builds. |
| Windows x64 | Portable VS0.6 build with Xbox-compatible controller support. Earlier builds were playtested with Pokémon Y. |

The [native menu profiles](src/core/frontend/mono_profile.h) check specific unpatched Pokémon Y (`0004000000055E00`) and Alpha Sapphire (`000400000011C500`) executables. Native labels are English. Alpha Sapphire's pause menu targets the early five-option layout. Other revisions and later events may require manual screen access.

**Pokémon X and Omega Ruby profile validation is deferred.** A game can run in the emulator without native menu support. Other titles use general layouts and manual controls.

The reused binaries show **0.6.0-rc1** on Android and **0.2.4-alpha** in Windows file properties. Use the published SHA-256 checksums to identify this release.

## Install

Download the asset for your platform from [Releases](https://github.com/pixelsinyapocket/Mono3DS/releases) and compare its SHA-256 hash with **SHA256SUMS.txt**. In PowerShell, use `Get-FileHash .\filename -Algorithm SHA256`. Supply your own lawfully obtained game files. No games, firmware or console keys are included.

### Android ARM64

1. **Early testers:** the public signing key differs from the development key. Back up your entire emulator user directory and verify your backup before uninstalling the development app. Android cannot install the public APK over that build. A fresh install may require remapping controls and granting permissions again.
2. Open the APK and allow installation from your chosen file manager if prompted. Choose a dedicated writable user directory, separate from other emulators, and select your games folder.
3. Select **Use this folder** and **Allow** to grant access to the chosen user directory. Start in landscape with **Mono3DS (Experimental)**, stereo off, Vulkan and 1× resolution.

### Windows x64

Extract the whole ZIP to a short, writable folder such as `C:\Mono3DS`. Long paths can prevent Windows from creating save directories. When moving an installation, move the entire folder with Mono3DS closed. Keep the empty **user** folder, plugins and DLLs beside **Mono3DS.exe**. Run the executable and open your game. Select **Mono3DS (Experimental)** in the screen layouts and turn stereoscopic 3D off. Back up **user** before replacing a portable installation.

## Build from source

Use Git with recursive submodules. GitHub’s automatic source ZIP omits the dependency checkouts. Use a short path without spaces on Windows.

~~~sh
git clone --branch v0.3.0-alpha --recurse-submodules https://github.com/pixelsinyapocket/Mono3DS.git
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
