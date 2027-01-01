# Building MO-F2A v0.1.0 Beta 4

This directory contains the source for the single-file plugin for Mental Omega 3.3.6.
For the ready-to-use binary, see [Releases](https://github.com/pathway-to-star/Mental-Omega-F2A/releases).

## Requirements

- 64-bit Windows and PowerShell 7
- Visual Studio 2022 Build Tools installed in the default location with the MSVC v143 x86/x64 tools
- Windows SDK 10.0.26100.0

The release used MSVC 14.44.35207. The target is Win32 x86, including on 64-bit Windows.
The compiler and linker use the Windows SDK and the static C++ runtime.
No game files are required to compile or run the offline tests.

## Build and test

From the repository root in PowerShell 7, run

```powershell
./build.ps1 -Test
```

The script builds in a new directory under the system temporary folder and prints
the path to `MOF2A-Private.dll`. To choose a different parent directory, pass
`-OutputRoot` with an existing writable path. Omit `-Test` to build only the plugin.

The script compiles `src/special_plugin.cpp` with `MO_BETA` and `MO_DUO_C3`.
The latter selects the shared multiplayer implementation. Beta 4 uses the
session checks in `src/direct_mode.h` and `src/party_mode.h` for up to eight players.

The optional tests compile `tests/x86_peers.cpp` and exercise order handling,
targeting, keyboard dispatch, player counts and plugin discovery with synthetic
fixtures. Some test labels refer to older versions because they cover historical
regressions. The tests never start a game or join a network session.

## Release reference

SHA-256 of the distributed Beta 4 DLL

```text
E33F4C5679DDC64F2C6EFC5174E2CE11827B227BB563DB27B7A2E3EFA3477901
```

Build timestamps and toolchain differences can change the hash of local builds.

## Running the plugin

Exit the game and client. Place only `MOF2A-Private.dll` beside
`MentalOmegaClient.exe` in a compatible 3.3.6 installation. Start the usual
client and play a new standard skirmish. To remove the plugin, close the game
and client and move the DLL out of the game directory.

Use multiplayer only in password-protected, unranked private matches with
no spectators. All participants must agree and use the same build. Room
privacy and remote versions cannot always be detected. Remove the DLL
before joining public matches. For skirmish only, rename the DLL to
`MOF2A-Solo.dll` and keep just one copy in the game directory.
