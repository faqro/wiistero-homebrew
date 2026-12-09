# Using Wiistero on the Nintendo Wii, 3DS and Wii U

The general guide (every option, the fetch helper, packs for other platforms) is the core's
[docs/using.md](https://github.com/faqro/wiistero/blob/main/docs/using.md). This page is the console-specific version.

You need devkitPro (`wii-dev` for devkitPPC, `3ds-dev` for devkitARM, `wiiu-dev` for devkitPPC and WUT), CMake 3.21 or newer for CMake projects, and `DEVKITPRO` set.

## 1. A pre-built pack (recommended)

Packs are published for every release of this repository (tag `v<core version>`), one per console:

| Target | Asset | Contains |
| --- | --- | --- |
| `wii-ppc` | `wiistero-<version>-wii-ppc.tar.xz` (+ `.pack.json`, `.sha256`) | headers, static libraries, `cmake/wiistero-config.cmake` |
| `3ds-armv6k` | `wiistero-<version>-3ds-armv6k.tar.xz` (+ `.pack.json`, `.sha256`) | the same, plus `wiistero.mk` |
| `wiiu-ppc` | `wiistero-<version>-wiiu-ppc.tar.xz` (+ `.pack.json`, `.sha256`) | the same as `wii-ppc` (for devkitPPC + WUT) |

### CMake game

```cmake
cmake_minimum_required(VERSION 3.21)
project(mygame LANGUAGES C CXX)                  # after -DCMAKE_TOOLCHAIN_FILE=.../WiiToolchain.cmake (or 3DSToolchain.cmake, WiiUToolchain.cmake)
set(CMAKE_CXX_STANDARD 17)

include(cmake/WiisteroFetch.cmake)               # copy cmake/WiisteroFetch.cmake from the Wiistero core at the tag you use
wiistero_use_prebuilt(TARGET wii-ppc TAG v0.27.0a4)         # 3ds-armv6k for the 3DS; for the Wii U: TARGET wiiu-ppc GIT https://github.com/faqro/wiistero-homebrew

add_executable(mygame main.cpp)
target_link_libraries(mygame PRIVATE wiistero::wiistero)     # + fat wiiuse bte for the Wii, if your game uses them
```

The helper downloads `wiistero-0.27.0a4-wii-ppc.pack.json` and the archive from
`https://github.com/faqro/wiistero-homebrew/releases/download/v0.27.0a4/`, verifies the SHA-256, unpacks into your build directory and
calls `find_package`. The pack's link line already carries libogc / libctru / WUT and the `--wrap` link options that make libjuice, usrsctp and
libdatachannel run on the console's sockets and threads. Without the helper: download and unpack an asset by hand and use
`-DCMAKE_PREFIX_PATH=<unpacked pack>` with `find_package(wiistero 0.27 CONFIG REQUIRED)`.

Turn the ELF into something runnable: `elf2dol` for the Wii (`boot.dol`), `3dsxtool` for the 3DS (`.3dsx`), `elf2rpl` and `wuhbtool` for the
Wii U (`.rpx`, `.wuhb`; the module's `wiistero_wiiu_package()` does both); see
[`examples/CMakeLists.txt`](../examples/CMakeLists.txt). The Wii U has no thread-local storage: your game must not use `thread_local` ([wiiu.md](wiiu.md)).

### Plain devkitARM Makefile (3DS)

```make
# Unpack wiistero-<version>-3ds-armv6k.tar.xz somewhere, for example into $(CURDIR)/wiistero
include $(CURDIR)/wiistero/wiistero.mk
CXXFLAGS += $(WIISTERO_CXXFLAGS)
LDFLAGS  += $(WIISTERO_LDFLAGS)
LIBS     += $(WIISTERO_LIBS)          # already ends with -lctru -lm
```

### Pinning

Use a tag (`v0.27.0a4`), and add `SHA256 <hash>` (from the `.pack.json`, field `archive.sha256`) to make a moved tag a build error.
Without `TAG` the newest *stable* release is used; the current releases are alphas (`a` stage), so pin one. See the core's
[versioning.md](https://github.com/faqro/wiistero/blob/main/docs/versioning.md) for what `0.27.0r5` / `0.27.0a4` mean.

## 2. Build from source

For a game that must build the library itself (to change options or patch something):

```cmake
# -DCMAKE_TOOLCHAIN_FILE=<checkout of this repository>/toolchains/WiiToolchain.cmake   (set on the command line: it must be known before project())
include(FetchContent)
FetchContent_Declare(wiistero GIT_REPOSITORY https://github.com/faqro/wiistero-homebrew.git GIT_TAG v0.27.0a4)
FetchContent_MakeAvailable(wiistero)       # fetches the core pinned in core.lock, mbedTLS and libdatachannel, cross-compiles them
target_link_libraries(mygame PRIVATE wiistero::wiistero)
```

Because the toolchain file has to be known before `project()`, `FetchContent` cannot also be what delivers it: clone (or vendor) this
repository, or copy the toolchain file into your project. Build options of the 3DS module (thread stack size, thread core/priority, socket
buffer size) are `WIISTERO_3DS_*` cache variables, see [3ds.md](3ds.md#tuning); the Wii U module has `WIISTERO_WIIU_THREAD_STACK_SIZE`, see
[wiiu.md](wiiu.md#tuning).

## 3. Build here, with or without a local core

```sh
git clone https://github.com/faqro/wiistero-homebrew && cd wiistero-homebrew
export DEVKITPRO=/opt/devkitpro
cmake -S . -B build-3ds -DCMAKE_TOOLCHAIN_FILE=toolchains/3DSToolchain.cmake        # core fetched at the tag in core.lock
cmake --build build-3ds -j                         # library + examples/basic-room + tests/hardware + wiistero_makefile
cmake --build build-3ds --target wiistero_pack     # stages the release pack (path: WIISTERO_PACK_STAGE_DIR in build-3ds/CMakeCache.txt)
```

(`-DCMAKE_TOOLCHAIN_FILE=toolchains/WiiToolchain.cmake` and `toolchains/WiiUToolchain.cmake` for the other two consoles.)

Developing the core and a console module together: clone both next to each other and add `-DWIISTERO_CORE_DIR=../wiistero`.
Docker instead of a local toolchain: `devkitpro/devkitppc` / `devkitpro/devkitarm` (CI pins them by digest in `.github/workflows/build.yml`).

On Windows with MSYS2's GNU make add `-DCMAKE_DEPENDS_USE_COMPILER=OFF` (compiler-generated dependency files contain `C:/` paths that
make rejects).

## Which one?

| | Pre-built pack | From source |
| --- | --- | --- |
| Time to first build | seconds | minutes (mbedTLS, libdatachannel, usrsctp, libjuice cross-compiled) |
| Reproducible | pinned by tag + SHA-256 | pinned by tag |
| Change Wiistero's build options | no (variants may be published) | yes |
