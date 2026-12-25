# wiistero-homebrew

Nintendo Wii, 3DS and Wii U and Sony PlayStation Vita platform modules for [Wiistero](https://github.com/faqro/wiistero), the Trystero 0.27.0 wire-protocol networking library for games.

This repository holds code only: the four console platform modules, the toolchain files, the shared console shims and patches, an example app and a hardware test app per console, and the
workflows that build and release them. The consoles are built and released **together**, at the same version as the Wiistero core release they were built against (pinned in [`core.lock`](core.lock)).

**Documentation lives in the Wiistero core repository.**

| Target | Module | Toolchain | Docs |
| --- | --- | --- | --- |
| `wii-ppc` | [`platforms/wii`](platforms/wii) | devkitPPC, libogc | [Nintendo Wii](https://github.com/faqro/wiistero/blob/main/docs/platforms/wii.md) |
| `3ds-armv6k` | [`platforms/3ds`](platforms/3ds) | devkitARM, libctru | [Nintendo 3DS](https://github.com/faqro/wiistero/blob/main/docs/platforms/3ds.md) |
| `wiiu-ppc` | [`platforms/wiiu`](platforms/wiiu) | devkitPPC, WUT | [Nintendo Wii U](https://github.com/faqro/wiistero/blob/main/docs/platforms/wiiu.md) |
| `vita-armv7` | [`platforms/vita`](platforms/vita) | VitaSDK | [PlayStation Vita](https://github.com/faqro/wiistero/blob/main/docs/platforms/vita.md) |
| none (experimental) | [`platforms/nds`](platforms/nds) | devkitARM, calico, libnds, dswifi | [Nintendo DS](https://github.com/faqro/wiistero/blob/main/docs/platforms/nds.md) |

The Nintendo DS module is **experimental**: it is not built, tested or released by GitHub Actions, and it is not part of the version-pinned release.
Build it locally (see its page); [`examples/arena`](examples/arena) is a small multiplayer game for the DS and Windows.

* Using Wiistero in a console game: [Installation](https://github.com/faqro/wiistero/blob/main/docs/getting-started/installation.md) and the platform pages above.
* Building this repository, testing on a console, and publishing releases: [Platform development](https://github.com/faqro/wiistero/blob/main/docs/platform-development/README.md).

## Quick start

Games use the pre-built packs published with every release of this repository:

```cmake
include(cmake/WiisteroFetch.cmake)        # from the Wiistero core repository, at the tag you use
wiistero_use_prebuilt(TARGET wii-ppc TAG v0.27.0a7)       # or 3ds-armv6k or vita-armv7; for wiiu-ppc add GIT https://github.com/faqro/wiistero-homebrew
target_link_libraries(mygame PRIVATE wiistero::wiistero)
```

Configure your game with the console's toolchain file from [`toolchains/`](toolchains) (or devkitPro's / VitaSDK's own).

## Building here

```sh
export DEVKITPRO=/opt/devkitpro
cmake -S . -B build-wii -DCMAKE_TOOLCHAIN_FILE=toolchains/WiiToolchain.cmake    # or 3DSToolchain.cmake, WiiUToolchain.cmake
cmake --build build-wii -j
cmake --build build-wii --target wiistero_pack
```

For the Vita: `export VITASDK=/usr/local/vitasdk` and `-DCMAKE_TOOLCHAIN_FILE=toolchains/VitaToolchain.cmake`.

For the experimental Nintendo DS module (devkitARM, `toolchains/NDSToolchain.cmake`; never built by GitHub Actions) see the [DS page](https://github.com/faqro/wiistero/blob/main/docs/platforms/nds.md).

Add `-DWIISTERO_CORE_DIR=../wiistero` to build against a local checkout of the core instead of the tag in `core.lock`.

## Layout

```
core.lock, VERSION                           the pinned core and this repository's version
toolchains/                                  devkitPPC / devkitARM / WUT / VitaSDK CMake toolchain files
platforms/wii, 3ds, wiiu, vita               the platform modules
platforms/common                             shared console code: pipe()/poll shims, CSPRNG hook, missing POSIX headers, libjuice patch
examples/basic-room, tests/hardware          the example and hardware test apps
.github/workflows                            ci, build, core-bump, release
```

## License

MIT, see [LICENSE](LICENSE). Dependencies fetched at build time: mbedTLS (Apache-2.0), libdatachannel (MPL-2.0) with libjuice (MPL-2.0), usrsctp (BSD) and plog (MIT).
