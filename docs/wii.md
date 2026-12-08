# Nintendo Wii port

The Wii backend is a self-contained platform module, `platforms/wii/`, implementing the Platform SPI
(`include/wiistero/spi/platform.h` in the Wiistero core); the rest of Wiistero is the shared core, which this repository builds
against the version pinned in `core.lock`. See
[platforms.md](https://github.com/faqro/wiistero/blob/main/docs/platforms.md) for how the modules fit together (and [3ds.md](3ds.md) for the Nintendo 3DS port).
Everything on this page is about the Wii module; how to use Wiistero in a game is in [using.md](using.md).

## Status (read this first)

| Piece | State |
| --- | --- |
| Protocol, crypto, signaling, actions, room logic | **Verified** on desktop (Windows, Linux) against Trystero 0.27.0 **and on the PowerPC build** (see below) |
| Build for the Wii (devkitPPC 16.2.0, libogc) | **Builds in CI** (job `wii`, pinned Docker image) and locally, WebRTC included. Output: `boot.dol` |
| Platform layer (`platforms/wii/`): `net_*` sockets, DNS, entropy, clock, mbedTLS hooks | **Runs** — verified in the Dolphin emulator |
| WebRTC engine on the Wii (libdatachannel + libjuice + usrsctp + mbedTLS on libogc) | **Ported and verified in Dolphin**: ICE (host and STUN-reflexive candidates), DTLS, SCTP data channels, interop with unmodified Trystero 0.27.0 |
| TLS (`wss://`) with certificate verification | **Verified in Dolphin** against the real public Nostr relays and MQTT brokers |
| Real Wii **hardware** ↔ browser/Trystero test | **Passed** — the release gate in [hardware-testing.md](hardware-testing.md) was verified on a console with release `v0.27.0a5` |

The emulator is a good proxy (the *exact* PowerPC binary runs on Dolphin's emulated IOS network stack, libogc and
SD card) but it is not a console, so the release gate in [hardware-testing.md](hardware-testing.md) is run on a real Wii; it has
passed (release `v0.27.0a5`, verified by the maintainer). Items that are still *unverified* (for example long-session memory) are listed
in [Known gaps](#known-gaps).

## What has been verified

The **hardware test agent** (`tests/hardware/`, the same code as the desktop interop peer) was built for the Wii and run
as `boot.dol` inside Dolphin 2509 (JIT, HLE), driven by the PC-side orchestrator against **unmodified Trystero 0.27.0**
(Google libwebrtc via Node):

| Scenario | Result |
| --- | --- |
| nostr / mqtt × trickle / non-trickle / password room, each in **both offer directions** | all pass: discovery, authenticated handshake, text / JSON / binary / metadata echo, broadcast, 300 KB and 200 KB chunked transfers, request/response, ping, disconnect detection |
| Public Nostr relays and public MQTT brokers (library defaults, `wss://`, CA bundle from the SD card, certificate verification on) | pass |
| SD card through libfat (config read, `hwtest.log` appended) | works |
| `--bench` (emulated console time) | PBKDF2-SHA256 600 000 iterations **≈ 30 s**; P-256 sign 28 ms, verify 98 ms, key generation 25 ms; SHA-256 1 MiB 191 ms; AES-256-GCM 1 MiB 1.5 s; heap in use ≈ 3.9 MB, about 13 MB of MEM1 and 55 MB of MEM2 still free while a session runs |

Also verified: the unit tests (23) and the whole desktop interop/robustness suite on Windows and Linux after every change
described below, and the CI-style clean build (fresh checkout, the workflow's exact commands) producing a `boot.dol`
that passes the same Dolphin run.

**Re-verified after the platform-module refactor** (the Wii code moved into `platforms/wii/` and the pieces shared with
the 3DS into `platforms/common/`, see [platforms.md](https://github.com/faqro/wiistero/blob/main/docs/platforms.md)): the new `boot.dol` was run in **Dolphin 2609b**
(JIT, HLE, host loopback) against unmodified Trystero 0.27.0. All six scenarios (nostr and mqtt × trickle / non-trickle /
password room) pass in both offer directions, and the public relays pass over `wss://` with certificate verification.

**After the move to `wiistero-homebrew` (0.27.0a4):** the library, example and hardware test app were rebuilt from this
repository against the new core (Platform SPI instead of a C++ interface) with devkitPPC, and a test game was linked against the
staged `wii-ppc` pack without compiling any dependency. The new `boot.dol` has **not** been run in Dolphin again since the move;
the core's desktop interop and robustness suites (unmodified Trystero 0.27.0) pass on the changed shared code.

The timings come from the emulator's time base and are an *estimate* of console speed (use `--bench` on the console
for the real numbers). They drive the advice in the checklist: avoid password rooms for casual play (the 600 000
PBKDF2 iterations are Trystero's protocol constant and cannot be lowered without breaking compatibility), and run key
derivation off the game thread, which the library does.

## Building

Most games should not build Wiistero at all: use the pre-built `wii-ppc` pack ([using.md](using.md)). To build the library,
the example and the hardware test app from this repository:

```sh
export DEVKITPRO=/opt/devkitpro          # devkitPro pacman group: wii-dev, devkitPPC 16.x
cmake -S . -B build-wii -DCMAKE_TOOLCHAIN_FILE=toolchains/WiiToolchain.cmake
cmake --build build-wii -j
# result: build-wii/examples/boot.dol, build-wii/tests/hardware/boot.dol; the pack: cmake --build build-wii --target wiistero_pack
```

The Wiistero core is fetched at the tag in `core.lock`; pass `-DWIISTERO_CORE_DIR=../wiistero` to build against a local core
checkout instead. `WIISTERO_HOMEBREW_BUILD_EXAMPLES` builds `examples/basic-room/wii_main.cpp`,
`WIISTERO_HOMEBREW_BUILD_HARDWARE_TEST` the hardware test app. For a game that builds the library from source, use
`FetchContent` on this repository and pass the same toolchain file for the whole project ([using.md](using.md)); link
`wiistero::wiistero` and the Wii libraries (`fat`, `wiiuse`, `bte`, `ogc`, `m`) as in `examples/CMakeLists.txt`. The module adds
its link options (`--wrap`, see below) to the `wiistero` target, so they follow it into your executable.

Without a local toolchain use the image CI uses (pinned by digest in `.github/workflows/build.yml`).

## Porting checklist

1. **Toolchain smoke test.** ✅ Builds in CI and locally. (`-DWIISTERO_BUILD_WEBRTC=OFF` selects a signaling-only
   build; it is not part of CI.) mbedTLS uses `platforms/wii/mbedtls_config.h` (selected automatically by the Wii
   platform module when `WII` is set).
2. **Networking.** ✅ `net_init()` on a helper thread, DNS via `net_gethostbyname`, blocking connect then
   non-blocking I/O (`net_ioctl(FIONBIO)`), `net_send`/`net_recv` error codes. Verified with `ws://` Nostr and MQTT
   relays and with the control connection of the test agent. *Hardware to confirm:* behaviour on the real IOS stack
   (see "Known gaps").
3. **TLS.** ✅ Verified with the public relays (Mozilla's `cacert.pem` on the SD card via `tls.caBundlePem`). Certificate
   validity uses the console clock; mbedTLS reads the *local-time* system clock, which is fine for certificates that
   are valid for months but see [Clock](#clock). `tls.verifyPeer=false` stays available for debugging and is not
   recommended.
4. **Entropy.** ✅ Implemented and plumbed everywhere: the Wii has no documented hardware RNG, so
   `platform_wii.cpp` seeds from CPU-timing jitter, the console ID and the time base; **feed more** with
   `wiistero::addEntropy()` (controller timing; the test app does this every frame). All randomness, including what
   libdatachannel's DTLS requests through PSA Crypto and ICE/SCTP, comes from Wiistero's single CTR-DRBG
   (`MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG`, `wiistero_console_random_buf` shim). The *quality* of the jitter on real silicon cannot be
   verified in an emulator; keep calling `addEntropy()`.
5. **WebRTC backend.** ✅ Ported and verified in Dolphin, see [Port notes](#port-notes-for-maintainers).
6. **Memory and CPU.** ✅ Numbers above. Defaults of the test agent: `maxPeers = 4`, `maxMessageBytes = 512 KiB`,
   `maxReceiveBytes = 2 MiB`; library defaults are larger (see `ResourceLimits`). *Hardware to confirm:* sustained
   memory over a long session (the 10-minute soak in [hardware-testing.md](hardware-testing.md)).
7. **Hardware test (release gate).** ✅ Passed on a real Wii with release `v0.27.0a5` (verified by the maintainer); procedure, tooling and checklist in
   [hardware-testing.md](hardware-testing.md). Repeat it before each release.

## Port notes (for maintainers)

What it took to run libdatachannel on libogc. Each item was found by running the PowerPC binary, and the code or
comment next to it says why.

**Build system**

* `toolchains/devkitPPC.cmake` adds `platforms/common/compat/include/` (headers libogc lacks: `sys/uio.h`, `ifaddrs.h`,
  `netinet/in_systm.h`, `netinet/ip.h`; shared with the 3DS port) with `-isystem`.
* `cmake/patches/libdatachannel_portable.cmake` in the core (with `WIISTERO_PATCH_DETACH=ON`) rewrites two
  `std::thread::detach()` calls (Wii only), and `platforms/common/patches/libjuice_random.cmake` gives libjuice a random
  source (shared with the 3DS port). Both run as FetchContent `PATCH_COMMAND`s that `platforms/wii/platform.cmake` composes with
  `wiistero_console_patch_command()`. Idempotent, and they fail loudly if upstream changes.
* usrsctp: libogc's `struct sockaddr` has `sa_len`, which makes usrsctp copy `sa_len` bytes of the `AF_CONN` address; its
  `sockaddr_conn` has no length byte, so the copy was empty and `usrsctp_bind()` failed with `EADDRNOTAVAIL`. The
  probe result is pre-seeded to `FALSE` (`wiistero_platform_prepare_dependencies()` in `platforms/wii/platform.cmake`).
* mbedTLS Wii config (`platforms/wii/mbedtls_config.h`, on top of the console config shared with the 3DS in
  `platforms/common/mbedtls_config_console.h`): `MBEDTLS_PLATFORM_MS_TIME_ALT`, `MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG`,
  no default entropy sources.
* 64-bit atomics do not exist on the Gekko CPU (no `std::atomic<int64_t>`).

**POSIX gaps filled** (`platforms/wii/compat/`, plus the pieces shared with the 3DS in `platforms/common/compat/`)

* `wii_posix.c` (always linked): `std::thread::detach()` is unsupported on this toolchain (`pthread_detach` returns
  `ENOSYS`, the throw then kills the program from the thread destructor); libogc releases a thread's stack only in
  `pthread_join()`. Wiistero uses `wiistero_thread::DetachedThread` (`include/wiistero/spi/detached_thread.hpp` in the core, join-on-detach
  enabled by the `WIISTERO_DETACH_BY_JOIN` definition that the Wii module sets), which joins
  finished threads, for its own and libdatachannel's detached threads (a stray `detach()` now leaks instead of
  crashing). `pthread_create` is wrapped (`--wrap`) so default-attribute threads get a **256 KiB** stack instead of
  libogc's fixed 64 KiB, which usrsctp plus logging overflowed (heap corruption, jump to address 0).
* `wii_compat.c` (WebRTC): IPv4-only `getaddrinfo`/`getnameinfo`/`getifaddrs` (the single interface from
  `net_gethostip()`) and `ioctl(FIONBIO)` applied to the *wrapped* `net_socket`
  id (libogc's POSIX `fcntl` does not reach IOS, leaving UDP sockets blocking so libjuice's thread never ran its
  timers).
* `common/compat/fake_pipe.c` (WebRTC, shared): an in-process `pipe()` with `poll`/`read`/`write`/`close` wrappers
  (libogc `poll()` only knows sockets, and the IOS stack may not offer loopback UDP, so libjuice's wake-up pipe cannot
  be a socket pair); `common/compat/console_random.c`: `wiistero_console_random_buf`, which forwards to the CSPRNG
  (libjuice's and usrsctp's random source).
* `socInit()` registers the `soc:` device behind libogc's POSIX `socket()`; without it `socket()` fails with `ENODEV`.

**Behaviour you need to know**

* **Clock.** The Wii stores *local* time (it has no timezone). Nostr events carry `created_at` and peers subscribe with
  `since: now`, so a console in UTC−5 was invisible to everyone. Wiistero corrects its clock from the HTTP `Date` header
  of the relay connection (`ClockConfig::syncFromRelays`, default on; `wiistero::unixTime()` returns the corrected
  time). Relays that send no `Date` header need `ClockConfig::offsetSeconds`.
* Unsigned timestamp subtraction: `now - lastTx` underflowed when a timestamp was taken a few ms after the poll's `now`
  (MQTT keepalive fired immediately). Desktop only worked because everything landed in the same millisecond. All such
  sites use `util::elapsedMs()` now.
* `Setting IP ToS failed` and `ICE-TCP is disabled` log warnings are expected on the Wii.
* mDNS `.local` ICE candidates from browsers are resolved by a short-lived thread (libdatachannel's resolver path,
  now on `DetachedThread`). **This path has not been exercised.** On a LAN prefer `--manual` browser tests with a
  browser that exposes host candidates, or rely on server-reflexive ones.

## Known gaps

Verified on desktop and in Dolphin, **not** verified on a console:

* Real IOS network stack behaviour: UDP receive buffer limits under load, `net_poll` edge cases, Wi-Fi power saving,
  DHCP/NAT variety. The in-process `pipe()` and non-blocking fixes were needed even in the emulator, so expect hardware
  to find more.
* Real CPU/memory pressure over long sessions; the numbers above are from emulated time.
* Entropy quality of the jitter source on real silicon.
* TURN-assisted connections (the scenario exists: `--turn-url … --relay-only`) and STUN-only across two NATs
  (`--manual --public` from a second network). STUN server-reflexive gathering *is* exercised: the agent gathered
  `srflx` candidates from the public STUN servers in Dolphin.
* mDNS candidate resolution (above) and IPv6 (libogc is IPv4-only; IPv6 candidates from peers are ignored).
* Wii U in vWii mode and the Wii mini variants.

## Threading model

`Client::update()` is the only place callbacks run, so game code never executes on a network thread:

* worker thread: relays, TLS, timers, handshake, actions
* libdatachannel threads: ICE/DTLS/SCTP (they only post work to the worker); libjuice has its own poll thread
* game thread: your loop calling `client.update()`

`WiisteroConfig::useWorkerThread = false` runs the engine inside `update()` instead (single-threaded; blocking DNS/
connect still happen on short-lived helper threads). Each default-attribute thread costs 256 KiB of heap.

## Wii-specific notes

* Persist the identity with `identityPath = "sd:/…/identity.key"` (libfat). The same file contents import into a
  browser via `importUserIdentity`.
* A CA bundle is required for `wss://` (the Wii has no trust store): ship Mozilla's `cacert.pem` and pass it in
  `tls.caBundlePem`; the console clock must be roughly right for certificate validity.
* Only IPv4 is used by libogc.
* Call `wiistero::addEntropy()` from controller input timing before `Client::initialize()` and periodically after.
