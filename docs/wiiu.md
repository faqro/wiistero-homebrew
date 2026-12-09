# Nintendo Wii U port

The Wii U backend is a self-contained platform module, `platforms/wiiu/`, implementing the Platform SPI
(`include/wiistero/spi/platform.h` in the Wiistero core); everything else is the same shared core the other platforms use, which this
repository builds against the version pinned in `core.lock`. It uses devkitPro's **devkitPPC and WUT** (the Wii U Toolchain). See
[platforms.md](https://github.com/faqro/wiistero/blob/main/docs/platforms.md) for how the modules fit together, [wii.md](wii.md) and
[3ds.md](3ds.md) for the other console ports (the Wii U shares the console helpers in `platforms/common/` with them) and
[using.md](using.md) for how to use Wiistero in a game.

## Status (read this first)

| Piece | State |
| --- | --- |
| Protocol, crypto, signaling, actions, room logic | Shared with every platform: **verified** on desktop against Trystero 0.27.0 |
| Build for the Wii U (devkitPPC 16.2.0, WUT 1.9.2) | **Builds** locally (Windows, devkitPro with MSYS2), WebRTC included. Output: `.rpx` and `.wuhb`, and the pack. A CI job (`wiiu`) and the release job build it in the `devkitpro/devkitppc` image; **they have not run yet** |
| Platform layer (`platforms/wiiu/`): nsysnet sockets, DNS, entropy, clock, mbedTLS hooks, thread creation | **Runs** — verified in the **Cemu 2.6** emulator |
| WebRTC engine on the Wii U (libdatachannel + libjuice + usrsctp + mbedTLS on WUT) | **Runs and passes the interop scenarios in Cemu** against unmodified Trystero 0.27.0 (see below) |
| TLS (`wss://`) with certificate verification | **Verified in Cemu** against the real public Nostr relays and MQTT brokers |
| Real Wii U **hardware** | **Not tested.** The release gate ([hardware-testing.md](hardware-testing.md)) has not been run on a console |

The emulator is a proxy, not a console. Cemu implements the system libraries (`nsysnet`, `nn_ac`, `coreinit`, ...) in software on
top of the host's network stack, and recompiles the Espresso code to host code. It cannot tell us about the real
nsysnet/IOS behaviour, Wi-Fi, real CPU speed (PBKDF2 will be much slower), memory pressure or the console's own clock, and the Cemu
versions of a few system calls are incomplete (see [Cemu notes](#cemu-notes)): behaviour that only the emulator shows is worked around in the module, and
behaviour that only a console shows is still unknown. Items that are unverified are listed in [Known gaps](#known-gaps).

## Testing

The hardware test agent (`tests/hardware/wiiu_main.cpp`, built by default into `wiistero_hwtest_wiiu.rpx` and `.wuhb`) is the Wii U
front end of the same agent code the other consoles and the desktop use (`agent.hpp` in the core repository's `tests/hardware/`). It
connects out to the PC-side orchestrator (`tests/hardware/run-hardware.mjs` in the core repository), which runs the interoperability
scenarios against unmodified Trystero 0.27.0. Procedure and options: [hardware-testing.md](hardware-testing.md); it needs
`sd:/wiistero/hwtest.ini` (`host=`, `port=`) and, for `--public`, `sd:/wiistero/cacert.pem`. WUT mounts the SD card as
`fs:/vol/external01`, so the agent reads `fs:/vol/external01/wiistero/hwtest.ini`.

Verified in **Cemu 2.6.0** (Windows), with the orchestrator on the same PC (`host=127.0.0.1`):

| Scenario | Result |
| --- | --- |
| nostr / mqtt × trickle / non-trickle / password room, each in **both offer directions** (`--both-directions`) | all six pass: discovery, authenticated handshake, text / JSON / binary / metadata echo, broadcast, 300 KB and 200 KB chunked transfers, request/response, ping, disconnect detection; no warnings or errors from the library |
| Public Nostr relays and public MQTT brokers (library defaults, `wss://`, CA bundle from the SD card, certificate verification on) | pass |
| On-device self-checks (shown on screen and logged) | exceptions, `std::thread`, detached threads, a **300 KiB stack in a worker thread** (the `__syscall_thread_create` wrapper) and a 100 ms sleep all behave |
| Probe (shown on screen and sent to the orchestrator) | a non-blocking `recv()` on an idle UDP socket returns at once with `EAGAIN`; `socket(AF_INET6)` is refused; `getifaddrs()` reports the interface address and mask |

Running it found problems that compiling could not; each is fixed in the module and explained under [Port notes](#port-notes):
`thread_local` cannot be linked, the emulator hangs on conditional trap instructions, `pthread_create()` failed in programs that never
called into Wiistero, and libjuice's `getaddrinfo()`/`getnameinfo()` calls need local implementations.

The timing numbers of the emulator do not transfer to a console; run the scenarios (and `--bench`) on hardware.

## Building

Most games should not build Wiistero at all: use the pre-built `wiiu-ppc` pack ([using.md](using.md)). To build the library, the example
and the hardware test app from this repository:

```sh
export DEVKITPRO=/opt/devkitpro          # devkitPro pacman group: wiiu-dev (devkitPPC 16.x, WUT, wut-tools)
cmake -S . -B build-wiiu -DCMAKE_TOOLCHAIN_FILE=toolchains/WiiUToolchain.cmake
cmake --build build-wiiu -j
```

The Wiistero core is fetched at the tag in `core.lock`; pass `-DWIISTERO_CORE_DIR=../wiistero` to build against a local core
checkout instead. The module needs a core from `v0.27.0a7` on: earlier releases keep a function-local `thread_local` in the core
(see [Port notes](#port-notes)) that cannot be linked on the Wii U.

`examples/basic-room/wiiu_main.cpp` is built by default into `build-wiiu/examples/basic_room_wiiu.rpx` / `.wuhb`; the hardware test
app into `build-wiiu/tests/hardware/wiistero_hwtest_wiiu.rpx` / `.wuhb`. Both come from the `wiistero_wiiu_package()` function that the
module defines (`elf2rpl`, then `wuhbtool`): use it for your own executable too. devkitPro's own `WiiU.cmake` toolchain
(`powerpc-eabi-cmake`) should work too because the module is selected from `WIIU` /
`NINTENDO_WIIU`, but that has not been tried. (On a Windows MSYS2 host add `-DCMAKE_DEPENDS_USE_COMPILER=OFF`: CMake's
compiler-generated dependency files contain `C:/` paths that GNU make rejects.)

Without a local toolchain use the image CI uses (`devkitpro/devkitppc`, pinned by digest in `.github/workflows/build.yml`).

### Running it

* **Aroma / Homebrew Launcher:** copy the `.wuhb` (Aroma) or the `.rpx` plus a `meta.xml` (Homebrew Launcher) to
  `sd:/wiiu/apps/<name>/`. CI publishes the whole SD layout as the `wiistero-hwtest-wiiu` artifact
  (`tests/hardware/sd-template-wiiu/` plus the binaries and a CA bundle).
* **Cemu:** `Cemu.exe -g <file>.rpx` (or `.wuhb`). The SD card is the `sdcard` folder of Cemu's user data directory (`%APPDATA%\Cemu\sdcard`,
  or `portable\sdcard` next to a portable Cemu), so `hwtest.ini` goes to `sdcard\wiistero\`; `host=127.0.0.1` reaches the orchestrator on the
  same PC. The agent appends everything it shows to `sdcard\wiistero\hwtest.log`. Cemu's own log (`log.txt`) also carries the `OSReport`
  output once its OSReport logging option (Debug > Logging) is on.

## Using Wiistero in a Wii U game

See [using.md](using.md) for the ways to get the library (pre-built pack, building from source). The short CMake version, with the pack:

```cmake
include(cmake/WiisteroFetch.cmake)         # from the Wiistero core repository at the tag you use
wiistero_use_prebuilt(TARGET wiiu-ppc GIT https://github.com/faqro/wiistero-homebrew TAG v0.27.0a4)

add_executable(mygame main.cpp)
target_link_libraries(mygame PRIVATE wiistero::wiistero)     # wut and m are part of the pack's link line
```

(`wiistero_use_prebuilt` knows `wii-ppc` and `3ds-armv6k` as belonging to this repository; for `wiiu-ppc` pass `GIT` as above.)
Configure the whole project with `-DCMAKE_TOOLCHAIN_FILE=<wiistero-homebrew>/toolchains/WiiUToolchain.cmake`, then turn the ELF into an
`.rpx` with `elf2rpl` (and a `.wuhb` with `wuhbtool`, see `examples/CMakeLists.txt`). The module adds its link options (`--wrap`, see
below) to `wiistero::wiistero`, so they follow it into your executable. The game code is the same as on any other platform
(`Client`, `Room`, `Action`; see `examples/basic-room/wiiu_main.cpp`); call `client.update()` once per frame and leave the
loop when `WHBProcIsRunning()` turns false.

**The toolchain file has to be known before the first `project()` call**: clone (or vendor) this repository first, pass
`-DCMAKE_TOOLCHAIN_FILE=<clone>/toolchains/WiiUToolchain.cmake` on the command line, and pull the library in with
`add_subdirectory(<clone>)`. With a pre-built pack none of this matters: the pack only contains static libraries.

## What the backend does

| Piece | How |
| --- | --- |
| Network start-up | WUT starts the socket library and an asynchronous connection to the access point before `main()` (`__init_wut_socket`); `networkInit()` does not block. The first TCP connection waits (up to 30 s, on its helper thread) until `ACIsApplicationConnected()` says the connection is up. A game that replaced `__init_wut_socket` gets the library started (and stopped) by Wiistero |
| TCP | `getaddrinfo()` + a non-blocking `connect()` with a `poll()` timeout; the signaling client then polls the socket |
| UDP / ICE | libjuice and usrsctp use WUT's POSIX socket layer (`socket`, `bind`, `sendto`, `recvfrom`, `poll` through nsysnet's `select`) |
| Entropy | No documented hardware RNG: CPU-timing jitter, the time bases and addresses seed mbedTLS' DRBG. **Feed controller and timing noise to `wiistero::addEntropy()`**, as the example does with the GamePad state |
| Clock | `OSGetTime()` through newlib. The console stores local time; the library corrects it from the relay's `Date` header (`ClockConfig::syncFromRelays`) |
| Threads | std::thread runs on WUT's newlib hooks (`OSCreateThread`); worker threads get a 512 KiB stack (`WIISTERO_WIIU_THREAD_STACK_SIZE`), WUT frees detached threads itself |
| Interfaces | `getifaddrs()` reports the one interface from `ACGetAssignedAddress()` and the subnet |
| Trust store | none exposed as PEM: pass `TlsConfig::caBundlePem` (the examples read `fs:/vol/external01/wiistero/cacert.pem`) |

## Port notes

Platform-specific things that the module works around, for maintainers (the code comments carry the details):

* **No thread-local storage.** WUT keeps per-thread data in coreinit; `elf2rpl` rejects the `TPREL` relocations of `thread_local`, and
  devkitPPC's GCC has no emulated-TLS mode. libdatachannel's one use (the random engine in `src/impl/utils.hpp`) is rewritten to a pthread key
  (`platforms/wiiu/patches/libdatachannel_tls.cmake`), and the one in the core (`reportDecryptErr`, up to `v0.27.0a6`) was replaced by a
  mutex-guarded map in `v0.27.0a7`. **Your own code must not use
  `thread_local` either** (`OSSetThreadSpecific` or pthread keys work). 64-bit `std::atomic` does not link either (no `libatomic` for the 750).
* **`-fno-if-conversion`.** libstdc++'s overflow checks (copying a `shared_ptr`, ...) become conditional trap instructions (`tweq`).
  They are no-ops on hardware, but **Cemu 2.6 hangs on every one of them** (a copy of any `shared_ptr` stalls forever). The toolchain file and the
  module add `-fno-if-conversion`, which keeps them as a compare plus an unconditional trap. Add the flag to your own code when you test in Cemu.
* **IPv4 only.** nsysnet has no IPv6. The module declares the IPv6 types libjuice, usrsctp and libdatachannel mention
  (`compat/include/netinet/in.h`, a standard-sized `sockaddr_storage` in `compat/include/sys/socket.h`, because WUT's is 16 bytes), refuses
  other families in `socket()`, and resolves IPv4 only.
* **Resolver shims** (`compat/wiiu_compat.c`, linked with `--wrap=getaddrinfo,freeaddrinfo,getnameinfo`). libjuice asks for `AF_UNSPEC`, `AI_ADDRCONFIG`
  and a `NULL` node; nsysnet implements only `AI_PASSIVE`, `AI_CANONNAME` and `AI_NUMERICHOST`. Lookups that need no DNS are answered locally,
  other names go to nsysnet, and `getnameinfo()` is numeric.
* **`pipe()` and `poll()`.** The shared emulated pipes (`platforms/common/compat/fake_pipe.c`) wake libjuice's poll thread; `poll()` reports a
  descriptor that was just closed by another thread as `POLLNVAL`. WUT's socket layer exposes 32 descriptors, so `poll()` handles at most 32.
* **`pthread_create()` and `--wrap`.** newlib's reference to `__syscall_thread_create` is weak: `--wrap` alone turns it into a null reference
  in a program that never pulls in the wrapper, and `std::thread` then throws `ENOSYS`. The module links with `-u __wrap___syscall_thread_create`.

### Tuning

| Cache variable | Meaning |
| --- | --- |
| `WIISTERO_WIIU_THREAD_STACK_SIZE` | default stack of worker threads in bytes (default 524288) |

## Cemu notes

Cemu 2.6's nsysnet is a thin layer over the host sockets with many assertions (it throws on a `setsockopt()` level or option it does not know, a
failed non-blocking `connect()` read back through `SO_ERROR`, and more), and some calls are missing: `getnameinfo()` and `freeaddrinfo()`
(a name lookup leaks its result there), `OSSetThreadRunQuantum` (a warning), `VPADInit` (a warning). `select()` with a `NULL` timeout returns at
once instead of blocking; Wiistero never asks for that. If something that works on the console crashes Cemu, the crash log
(`log.txt` after a crash) lists the guest call stack.

## Known gaps

* **Real hardware has not been tested**: nsysnet's behaviour for the calls above, Wi-Fi association timing (`ACConnectAsync`), the 32-socket
  limit under many peer connections, memory and CPU headroom, the console clock.
* `getifaddrs()` falls back to a `/24` mask if the subnet cannot be read.
* The platform layer has no hardware entropy source; see [Entropy](#what-the-backend-does).
* The CI and release jobs for the Wii U are written but have not run.
* `wiistero_use_prebuilt` in the core knows the first-party targets `wii-ppc` and `3ds-armv6k`; `wiiu-ppc` needs `GIT <this repository>`.
