# wiistero-homebrew

**Wiistero for the Nintendo Wii, Nintendo 3DS and Nintendo Wii U.** This repository holds the three console [platform modules](https://github.com/faqro/wiistero/blob/main/docs/platforms.md)
for [Wiistero](https://github.com/faqro/wiistero), the Trystero 0.27.0 wire-protocol networking library for games, plus everything
they share (the devkitPro POSIX shims, the mbedTLS console configuration, the dependency patches), the toolchain files, the console example
apps and the hardware test apps. The consoles are built and released **together**, from one codebase, automatically.

The Wiistero core itself is not in this repository: it is pulled in at the version pinned in [`core.lock`](core.lock) (a git URL plus a tag).

| Target | Platform module | Toolchain | Output |
| --- | --- | --- | --- |
| `wii-ppc` | [`platforms/wii`](platforms/wii) | devkitPPC 16.x, libogc | `boot.dol`, and the pre-built pack |
| `3ds-armv6k` | [`platforms/3ds`](platforms/3ds) | devkitARM 16.x, libctru | `.3dsx`, and the pre-built pack (with `wiistero.mk`) |
| `wiiu-ppc` | [`platforms/wiiu`](platforms/wiiu) | devkitPPC 16.x, WUT | `.rpx` / `.wuhb`, and the pre-built pack |

Status: the Wii and 3DS ports build with the complete WebRTC stack, passed the interoperability scenarios against unmodified Trystero 0.27.0 in the
Dolphin and Azahar emulators, and **passed the real-hardware release gate** on a Wii and a 3DS (release `v0.27.0a5`, verified by the maintainer): [docs/wii.md](docs/wii.md), [docs/3ds.md](docs/3ds.md).
The Wii U port builds the same stack and passes the same scenarios (and the public `wss://` relays) in the **Cemu** emulator; it has **not** been tested on a real Wii U yet: [docs/wiiu.md](docs/wiiu.md).

## Use it in a game

**Pre-built (recommended): nothing is compiled except your game.** Every release of this repository publishes a pack per console as a GitHub
release asset, tagged with the same version as the core release it was built against (`v0.27.0a4`).

```cmake
include(cmake/WiisteroFetch.cmake)       # one file, from the core repository at the tag you use; copy it into your project
wiistero_use_prebuilt(TARGET wii-ppc TAG v0.27.0a4)          # or 3ds-armv6k; the repository defaults to this one (for wiiu-ppc add GIT https://github.com/faqro/wiistero-homebrew)
target_link_libraries(mygame PRIVATE wiistero::wiistero)
```

Configure your game with the console toolchain (`-DCMAKE_TOOLCHAIN_FILE=<this repository>/toolchains/WiiToolchain.cmake`,
`3DSToolchain.cmake` or `WiiUToolchain.cmake`, or devkitPro's own). A plain devkitARM Makefile uses `wiistero.mk` from the 3DS pack. Details, every variant and
troubleshooting: [docs/using.md](docs/using.md).

**From source** (when you need to change something): `FetchContent` this repository at a tag with the console toolchain, or build it in a
checkout:

```sh
export DEVKITPRO=/opt/devkitpro
cmake -S . -B build-wii -DCMAKE_TOOLCHAIN_FILE=toolchains/WiiToolchain.cmake        # or 3DSToolchain.cmake, WiiUToolchain.cmake
cmake --build build-wii -j                                  # library, example and hardware test app
cmake --build build-wii --target wiistero_pack              # the same pack the release publishes
```

Pass `-DWIISTERO_CORE_DIR=../wiistero` to build against a local checkout of the core instead of the pinned tag.

## Repository layout

```
CMakeLists.txt, cmake/WiisteroCore.cmake   picks the console from the toolchain, adds the core (core.lock or WIISTERO_CORE_DIR)
core.lock                                  the core version this repository builds against (git URL + tag)
VERSION                                    this repository's release version (= the core's, plus an optional -pK)
toolchains/                                devkitPPC / devkitARM / WUT CMake toolchain files
platforms/wii, platforms/3ds, platforms/wiiu   the platform modules (SPI implementation, libogc/libctru/WUT shims, mbedTLS config, pack hooks)
platforms/common                           code the consoles share: pipe()/poll shims, CSPRNG hook, missing POSIX headers, libjuice patch
examples/basic-room                        a minimal room for each console
tests/hardware                             the console test apps (the scenarios and the PC-side orchestrator are in the core repository)
docs/                                      wii.md, 3ds.md, wiiu.md, hardware-testing.md, using.md
.github/workflows                          ci (path-filtered), build (reusable), core-bump, release
```

## Automatic builds

* `ci.yml` is path-filtered: the Wii job runs only when the Wii module (or something all consoles share) changes; the 3DS and Wii U jobs likewise.
* `core-bump.yml` follows the core: when a new core release appears it pushes a branch updating `core.lock` and `VERSION`, **builds the Wii, 3DS and Wii U
  modules on it (the only place the consoles are built for a core change; the core's own CI builds no console)**, and only if all builds pass opens a pull request and
  merges it. That only updates this repository; it does not publish a release. `ci.yml` skips the bump branch and the commit that merges it.
* `release.yml` runs **only when you publish a GitHub release** here (or start it by hand for an existing release tag): create a release whose tag
  is `v<VERSION>` (for example `v0.27.0a4`; mark a/b/rc versions as pre-releases) and the workflow builds the consoles at that tag and attaches
  the attested `wii-ppc`, `3ds-armv6k` and `wiiu-ppc` packs to it. It never creates a release itself. A platform-only fix is released by setting `VERSION` to
  `<core version>-p<K>` and releasing that tag.

How all of this fits together, and the one-time repository setup: the core's [docs/ci.md](https://github.com/faqro/wiistero/blob/main/docs/ci.md).

## Contributing a new console or toolchain family

The PS Vita, PS3, and PSP platforms are planned for this repository. A platform for another toolchain family (GameCube, ...) belongs in its own repository, or here if it shares this repository's
devkitPro shims. It needs a platform module ([how](https://github.com/faqro/wiistero/blob/main/docs/platforms.md#writing-a-platform-module)),
a `CMakeLists.txt` like this one's, and the workflow files above; nothing has to be registered with the core.

## License

MIT, see [LICENSE](LICENSE). Dependencies fetched at build time: mbedTLS (Apache-2.0), libdatachannel (MPL-2.0) with libjuice (MPL-2.0),
usrsctp (BSD) and plog (MIT); the patches applied to them are in the core's `cmake/patches/` and this repository's `platforms/*/`.
