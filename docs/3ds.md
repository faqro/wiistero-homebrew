# Nintendo 3DS port

The 3DS backend is a self-contained platform module, `platforms/3ds/`, implementing the Platform SPI
(`include/wiistero/spi/platform.h` in the Wiistero core); everything else is the same shared core the Wii and hosted builds
use, which this repository builds against the version pinned in `core.lock`. See
[platforms.md](https://github.com/faqro/wiistero/blob/main/docs/platforms.md) for how the modules fit together and [wii.md](wii.md) for the Wii port, which shares the
console-specific helpers in `platforms/common/`. How to use Wiistero in a game is in [using.md](using.md).

## Status (read this first)

| Piece | State |
| --- | --- |
| Protocol, crypto, signaling, actions, room logic | Shared with every platform: **verified** on desktop against Trystero 0.27.0 |
| Build for the 3DS (devkitARM 16.1.0, libctru) | **Builds** locally (Windows, devkitPro) and in CI (job `3ds`, pinned Docker image), WebRTC included. Output: `.3dsx` and the pack with `wiistero.mk` |
| Platform layer (`platforms/3ds/`): libctru `soc:U` sockets, DNS, hardware RNG, clock, mbedTLS hooks, thread creation | **Runs** — verified in the Azahar emulator |
| WebRTC engine on the 3DS (libdatachannel + libjuice + usrsctp + mbedTLS on libctru) | **Runs and passes the interop scenarios in Azahar** against unmodified Trystero 0.27.0 (see below) |
| TLS (`wss://`) with certificate verification | **Verified in Azahar** against the real public Nostr relays and MQTT brokers |
| Real 3DS **hardware** | **Passed** — the release gate ([hardware-testing.md](hardware-testing.md)) was verified on a console with release `v0.27.0a5` |

The emulator is a proxy, not a console. Azahar implements the system services (`soc:U`, `ps:ps`, `apt`, ...) in
software on top of the host's network stack and random number generator, and runs the ARM11 code through a JIT at host
speed. It cannot tell us about the real Wi-Fi/`soc:U` behaviour, real CPU speed (PBKDF2 will be much slower), memory
pressure (the 3DS has far less RAM than the emulator's host) or the console's own clock. That is why the release gate runs on a real 3DS;
it has passed (release `v0.27.0a5`, verified by the maintainer). Items that are still *unverified* are listed in [Known gaps](#known-gaps).

## Testing

The hardware test agent (`tests/hardware/3ds_main.cpp`, built by default into `wiistero_hwtest_3ds.3dsx`) is the 3DS front end of the same
agent code the Wii and desktop use (`agent.hpp` in the core repository's `tests/hardware/`). It connects out to the
PC-side orchestrator (`tests/hardware/run-hardware.mjs` in the core repository), which runs the interoperability scenarios against unmodified
Trystero 0.27.0. Procedure and options: [hardware-testing.md](hardware-testing.md); it needs
`sdmc:/3ds/wiistero/hwtest.ini` (`host=`, `port=`) and, for `--public`, `sdmc:/3ds/wiistero/cacert.pem`.

Verified in **Azahar 2127.1** (Windows), with the orchestrator on the same PC (`host=127.0.0.1`):

| Scenario | Result |
| --- | --- |
| nostr / mqtt × trickle / non-trickle / password room, each in **both offer directions** | all six pass: discovery, authenticated handshake, text / JSON / binary / metadata echo, broadcast, 300 KB and 200 KB chunked transfers, request/response, ping, disconnect detection; no warnings or errors from the library |
| Public Nostr relays and public MQTT brokers (library defaults, `wss://`, CA bundle from the SD card, certificate verification on) | pass |
| On-device self-checks (shown on screen and logged) | exceptions, `std::thread`, detached threads, a **128 KiB stack in a worker thread** (the `__syscall_thread_create` wrapper) and a 100 ms sleep all behave |

Running it found two problems that compiling could not, both fixed:

* libctru's `poll()` fails the **whole call** with `EBADF` (or `ENODEV`) when one descriptor was just closed by another
  thread. libjuice polls every connection from one thread and closes agents from others, so its poll thread logged
  `poll failed` and exited; every later ICE agent was then never polled and some sessions failed with
  `peer-connect-failed`. `poll` is now wrapped to report such descriptors as `POLLNVAL`, as POSIX does
  (`platforms/common/compat/fake_pipe.c`; shared with the Wii, where libogc never failed this way).
* libjuice asks for `AF_UNSPEC`, so it tried IPv6 sockets (`ENODEV`) and sent STUN requests to IPv6 addresses
  (`EAFNOSUPPORT`). `getaddrinfo` is now wrapped to resolve IPv4 only (`ctru_compat.c`).

The timing numbers of the emulator do not transfer to a console; run the scenarios (and `--bench`) on hardware.

## Building

Most games should not build Wiistero at all: use the pre-built `3ds-armv6k` pack ([using.md](using.md)). To build the library,
the example and the hardware test app from this repository:

```sh
export DEVKITPRO=/opt/devkitpro          # devkitPro pacman group: 3ds-dev (devkitARM 16.x, libctru)
cmake -S . -B build-3ds -DCMAKE_TOOLCHAIN_FILE=toolchains/3DSToolchain.cmake
cmake --build build-3ds -j
```

The Wiistero core is fetched at the tag in `core.lock`; pass `-DWIISTERO_CORE_DIR=../wiistero` to build against a local core
checkout instead. `examples/basic-room/3ds_main.cpp` is built by default into `build-3ds/examples/basic_room_3ds.3dsx` (copy it to
`sdmc:/3ds/` and start it from the Homebrew Launcher). `-DWIISTERO_BUILD_WEBRTC=OFF` selects a signaling-only build.
The toolchain file was written and tested on Windows (devkitPro with MSYS2); devkitPro's own `3DS.cmake` toolchain should
work too because the module is selected from `NINTENDO_3DS`, but that has not been tried. (On a Windows MSYS2 host add
`-DCMAKE_DEPENDS_USE_COMPILER=OFF`: CMake's compiler-generated dependency files contain `C:/` paths that GNU make rejects.)

Without a local toolchain use the image CI uses (pinned by digest in `.github/workflows/build.yml`).

## Using Wiistero in a 3DS game

See [using.md](using.md) for the three ways to get the library (pre-built pack, plain Makefile, building from source). The short
CMake version, with the pack:

```cmake
include(cmake/WiisteroFetch.cmake)         # from the Wiistero core repository at the tag you use
wiistero_use_prebuilt(TARGET 3ds-armv6k GIT https://github.com/faqro/wiistero-homebrew TAG v0.27.0a4)

add_executable(mygame main.cpp)
target_link_libraries(mygame PRIVATE wiistero::wiistero)     # ctru and m are part of the pack's link line
```

Configure the whole project with `-DCMAKE_TOOLCHAIN_FILE=<wiistero-homebrew>/toolchains/3DSToolchain.cmake` (or devkitPro's own),
then turn the ELF into a `.3dsx` with `3dsxtool` (see `examples/CMakeLists.txt`). The module adds its link options (`--wrap`, see
below) to `wiistero::wiistero`, so they follow it into your executable. The game code is the same as on any other platform
(`Client`, `Room`, `Action`; see `examples/basic-room/3ds_main.cpp`); call `client.update()` once per frame.

**The toolchain file has to be known before the first `project()` call**, so `FetchContent` cannot be the thing that
downloads it: clone (or vendor) this repository first, pass `-DCMAKE_TOOLCHAIN_FILE=<clone>/toolchains/3DSToolchain.cmake` on the
command line, and pull the library in with `add_subdirectory(<clone>)` (or `FetchContent_MakeAvailable` once the toolchain
is already in use). With a pre-built pack none of this matters: the pack only contains static libraries.

### From a plain devkitARM Makefile

A game that uses devkitPro's usual `Makefile` template does not need CMake for itself, and with the pre-built pack it does not need
it for Wiistero either: unpack `wiistero-<version>-3ds-armv6k.tar.xz`; `wiistero.mk` sits next to its `include/` and `lib/`:

```make
include path/to/wiistero-pack/wiistero.mk
```

The same file (with absolute paths) is produced when building from source. Build Wiistero once with the toolchain file
(`cmake --build build-3ds`); the `wiistero_makefile` target, part of `all`, copies the ten static libraries to
`build-3ds/wiistero-core/wiistero-3ds/lib/` and writes `build-3ds/wiistero-core/wiistero-3ds/wiistero.mk` next to
them:

```make
include path/to/build-3ds/wiistero-core/wiistero-3ds/wiistero.mk
CXXFLAGS += $(WIISTERO_CXXFLAGS)
LDFLAGS  += $(WIISTERO_LDFLAGS)     # -L for the libraries and the --wrap options
LIBS     := $(WIISTERO_LIBS) $(LIBS)
```

`WIISTERO_LIBS` has the libraries in a link order that works (inside `--start-group`/`--end-group`) followed by
`-lctru -lm`. `WIISTERO_LDFLAGS` carries the `--wrap` options (`__syscall_thread_create`, `poll`, `read`, `write`, `close`,
`fcntl`, `getaddrinfo`). Forgetting them is **not** a link error: the unwrapped functions still resolve, and the
libraries then run on libctru's own versions, which breaks libjuice's poll thread and the 256 KiB thread stacks at run time.

### Switching Nostr ⇄ MQTT at run time

This applies to every platform. One initialized `Client` serves both backends: `setStrategy(strategy, relayUrls)` changes the
strategy and the relay URL list together (an empty list means that backend's defaults), `setRelayUrls()` changes only the
list, and `reconnectWithStrategy(room, strategy, relayUrls)` does both and rejoins. Rooms that are already joined keep the
relays they started with. Do not destroy and re-create a `Client` to change the signaling backend.

```cpp
client.setStrategy(SignalingStrategy::MQTT, {"wss://broker.emqx.io:8084/mqtt"});
auto room = client.joinRoom("ABCD");        // same room code, other backend
```

When to give up on a backend and in which order to try them (for example after a `relay-failed` error or when no peer shows
up) is application policy and is not built into the library.
Earlier versions leaked every room that was left: `Room::leave()` (or destroying a `Room`) did not free the room's relays,
its action handlers or the copies of `tlsConfig.caBundlePem` the relays hold, because the room's shared state and its
network core referenced each other with `shared_ptr`. Measured on the 3DS build (200 KB CA bundle, one relay): about
396 KiB of heap per join/leave, almost all of it two copies of the CA bundle plus the relay / room objects that held them.
This is fixed: a left room is freed once its
teardown has run (the last reference is released on the engine thread, so call `client.update()` after `leave()` when
you run without the worker thread). The `left_rooms_are_freed` unit test guards it.

## What the backend does

| Platform function | 3DS implementation |
| --- | --- |
| `networkInit` / `networkShutdown` | `socInit()` with a 1 MiB page-aligned buffer (reference counted). If the game already called `socInit()`, Wiistero uses that session and leaves it running at shutdown |
| `connectTcp` | `getaddrinfo` (IPv4), non-blocking `connect` + `poll` so that the connect timeout is honoured, `SO_ERROR` check |
| `sockSend` / `sockRecv` / `sockClose` | `send` / `recv` / `close` on the non-blocking socket; `EAGAIN`/`EWOULDBLOCK`/`EINPROGRESS` map to `kWouldBlock` |
| `gatherEntropy` | the **PS service hardware RNG** (`PS_GenerateRandomBytes`); CPU-timing jitter and the tick counter only if the service is unavailable. Still call `wiistero::addEntropy()` with input timing, it costs nothing |
| `sleepMs` | `svcSleepThread` |
| `systemCaBundlePem` | empty: there is no PEM trust store for homebrew, supply a bundle in `tls.caBundlePem` (e.g. Mozilla's `cacert.pem` from the SD card) |
| `mbedtls_ms_time` | `svcGetSystemTick()` |

### POSIX gaps filled (`platforms/3ds/compat/` and `platforms/common/compat/`)

libctru implements sockets, `poll`, `getaddrinfo` and friends, so far less is needed than on the Wii, but libjuice, usrsctp
and libdatachannel use a few things it lacks:

* `ctru_threads.c`: newlib's `pthread_create` (and so `std::thread`) goes through `__syscall_thread_create`, which libctru
  implements with a **32 KiB** stack at the lowest priority. That is too small for libdatachannel's threads (the Wii port
  hit the same wall at 64 KiB), so the call is wrapped (`--wrap=__syscall_thread_create`): worker threads get a
  **256 KiB** stack, the priority of the creating thread, and run on core 0. See [Tuning](#tuning).
* `ctru_compat.c`: `getifaddrs()` (the single Wi-Fi interface, from `SOCU_GetIPInfo`), the `in6addr_*` constants, an
  IPv4-only `getaddrinfo()` wrapper, and an `fcntl()` wrapper so that libjuice/libdatachannel's `O_NONBLOCK` call on
  their emulated pipe is harmless.
* `common/compat/fake_pipe.c` (shared with the Wii): an in-process `pipe()` plus `poll`/`read`/`write`/`close`
  wrappers, because libctru has no `pipe()` and its `poll()` only knows sockets (libjuice wakes its poll thread through a
  pipe). The `poll` wrapper also reports a descriptor closed by another thread as `POLLNVAL` instead of failing the call
  (see [Testing](#testing)).
* `compat/include/netinet/in.h` and `net/if.h`: libctru has no IPv6 at all, but libjuice, usrsctp and libdatachannel name
  `struct sockaddr_in6`, `in6_addr`, `IPPROTO_IPV6`, ... The wrapper adds the types; IPv6 sockets are never created
  (usrsctp is built with `sctp_inet6=OFF`).
* `compat/ctru_extras.h` (force-included into usrsctp and libdatachannel): `SOCK_SEQPACKET`, `MSG_EOR`, `MSG_TRUNC`,
  the `cmsg` macros, `htons()` & co.
* `cmake/patches/libdatachannel_portable.cmake` (core) and `platforms/common/patches/libjuice_random.cmake`: a `uint32_t`/`unsigned int`
  mismatch in libdatachannel's `rtp.cpp` (`uint32_t` is `unsigned long` on devkitARM) and a CSPRNG for libjuice's ICE credentials.
* The dependencies are built **without** `-fPIC`: libdatachannel forces it on, which gives its `thread_local` variables
  the dynamic TLS model (`__tls_get_addr`), and libctru only implements the static one.
* mbedTLS (`platforms/3ds/mbedtls_config.h`, on top of the console config shared with the Wii): no OS entropy, no
  POSIX clock, PSA random from Wiistero's CSPRNG, 8 KiB TLS records.

## Tuning

Set these CMake cache variables (or the matching `-D` compile definitions) when configuring a 3DS build:

| Variable | Default | |
| --- | --- | --- |
| `WIISTERO_3DS_THREAD_STACK_SIZE` | `262144` | stack of every `std::thread`, including libdatachannel's |
| `WIISTERO_3DS_THREAD_PRIORITY_OFFSET` | `0` | added to the creating thread's priority (lower value = higher priority), clamped to `0x18..0x3F` |
| `WIISTERO_3DS_THREAD_CORE` | `0` | libctru core id; `1` is the system core (Old 3DS needs `APT_SetAppCpuTimeLimit()`), `2`/`3` exist on the New 3DS only |
| `WIISTERO_3DS_SOC_BUFFER_SIZE` | `0x100000` | `soc:U` buffer; a multiple of `0x1000`. Raise it when many peers are connected |

## 3DS-specific notes

* **Memory.** An Old 3DS application has little RAM (64 MB, shared between the heap and linear memory) and a 3DS game
  uses most of it. Wiistero adds the SOC buffer (1 MiB), 256 KiB per thread (libdatachannel starts several, plus libjuice's
  poll thread) and mbedTLS buffers. Keep `config.limits` (`maxPeers`, `maxMessageBytes`, `maxReceiveBytes`) low and check the
  heap/linear-heap split (`__ctru_heap_size`) of your game. Measured in Azahar (not on a console), whole app including
  the game: about 2 MiB in use right after `initialize()` with a 200 KB / 118-certificate Mozilla CA bundle, about 2 MB
  more for one joined room with one connected peer, about 0.7 MB for a second `Client`.
* **Start-up time.** `Client::initialize()` runs on the calling thread: 51 ms with an existing `identity.key` and 137 ms
  when the key has to be generated, on the PC running Azahar. Expect more on an ARM11 (not measured); call it from a
  loading screen.
* **CPU.** The ARM11 cores are slow: a password room's PBKDF2 (600 000 iterations, Trystero's protocol constant) will take
  a long time. Run key derivation off the game thread (the library does) and avoid password rooms for casual play.
* **Threads.** Only core 0 is used by default, so networking threads compete with the game thread. They share its
  priority; keep the main loop sleeping in `gspWaitForVBlank()` as in the example.
* **Clock.** Like the Wii, the 3DS keeps the *user's local time*, not UTC. Wiistero corrects its clock from the HTTP `Date`
  header of the relay connection (`ClockConfig::syncFromRelays`, default on), which Nostr needs. The correction was
  seen working with an emulated clock about 18 000 s off; `wiistero::unixTime()` returns the corrected time.
* **Wi-Fi.** `socInit()` succeeds without a connection; `connectTcp` then fails with a normal error. Check Wi-Fi state with
  `acInit()`/`acWaitInternetConnection()` in your game if you want a nicer message.
* **Storage.** Persist the identity with `identityPath = "sdmc:/…/identity.key"`; the same file imports into a browser
  through `importUserIdentity`.
* **IPv4 only**, like the console's network stack.

## Known gaps

Verified in Azahar (see [Testing](#testing)), **not** verified on a console:

* Real `soc:U` behaviour: UDP receive buffer limits under load, `poll` edge cases, non-blocking `connect` / `SO_ERROR`
  against a real access point, Wi-Fi power saving, DHCP/NAT variety. Azahar maps the socket service onto the host's
  sockets and talked to `127.0.0.1` here.
* Thread scheduling on core 0 with a real game loop, and memory pressure: the emulator host has gigabytes, an Old 3DS
  application about 64 MB. Nothing has been measured (`--bench` prints the heap figures on a console).
* Speed: the emulator's JIT runs at host speed, so the password-room timings (about 57 s each here, mostly PBKDF2) say
  nothing about the ARM11. Expect far worse on an Old 3DS.
* Entropy: Azahar's `PS_GenerateRandomBytes` comes from the host; the real service's availability in every homebrew
  environment (Homebrew Launcher, CIA) has not been tested.
* TURN, STUN across two NATs, mDNS candidate resolution, IPv6 (ignored). Also not run: CI's `3ds` job.
