# Hardware testing (Wii, 3DS and Wii U ↔ Trystero 0.27.0)

This is the release gate from [wii.md](wii.md) (the Wii; the same procedure applies to the 3DS and the Wii U, see the notes at the end): the same interoperability scenarios that run in CI on the desktop, but
with the Wiistero peer running **on a Wii** and unmodified Trystero 0.27.0 running on your PC (and, optionally, in a
browser). You only need a Wii with the Homebrew Channel, an SD card, and a PC on the same network.

The release gate has been passed on a real Wii and a real 3DS (release `v0.27.0a5`, verified by the maintainer); repeat it before each release.
The Wii U has been run only in the Cemu emulator so far (see [wiiu.md](wiiu.md)); its release gate on a real console is still open.
The test program was also run end to end on the PowerPC build inside the Dolphin emulator (see
[Evidence](#evidence-from-the-emulator)); the console run adds what an emulator cannot: the real Wi-Fi/IOS stack, real
timing, memory and CPU limits, and the real clock.

## What you need

* A Wii (or Wii mode of a Wii U) with the Homebrew Channel and an SD/SDHC card (FAT32).
* A PC on the **same LAN** with Node.js 18 or newer (22 recommended).
* The Wii test app: `boot.dol` plus the SD card layout. Either
  * download the **`wiistero-hwtest-wii`** artifact from the latest CI run (job `wii`), or
  * build it yourself with devkitPPC, see [Building the test app](#building-the-test-app).

## One-time setup

1. **SD card.** Unpack the artifact onto the SD card root. You should end up with
   * `apps/wiistero-hwtest/boot.dol` and `apps/wiistero-hwtest/meta.xml`
   * `wiistero/hwtest.ini.example` and `wiistero/cacert.pem` (Mozilla's CA bundle, needed only for `--public`)
2. **Configure.** Copy `wiistero/hwtest.ini.example` to `wiistero/hwtest.ini` and set `host=` to your PC's LAN address.
3. **PC.**
   ```sh
   git clone https://github.com/faqro/wiistero && cd wiistero/tests/interop && npm install   # the Wiistero core: orchestrator + Trystero harness
   ```
4. **Firewall.** The orchestrator opens the control port (default 7777) and two local signaling servers on random
   ports. Allow `node` through the firewall for *private* networks (Windows shows a prompt the first time).
5. **Console clock.** Set the date and time in the Wii settings. The Wii stores *local* time (it has no timezone);
   Wiistero corrects for that automatically, see [Clock](#clock).

## Running the tests

On the PC, in the Wiistero core repository:

```sh
cd tests/hardware
node run-hardware.mjs                  # prints this PC's LAN address and waits for the Wii
```

Then start **Wiistero hardware test** from the Homebrew Channel. The Wii shows its progress on screen, connects to the PC
and the PC runs every scenario:

| Scenario | What it proves |
| --- | --- |
| `nostr trickle`, `nostr non-trickle`, `nostr password room` | discovery over a Nostr relay, authenticated handshake, text/JSON/binary/metadata echo, broadcast, 300 KB and 200 KB chunked transfers, request/response, ping, disconnect detection, with and without trickle ICE and with a room password |
| `mqtt …` (same three) | the same over an MQTT 3.1.1 broker |

Useful options:

| Option | Effect |
| --- | --- |
| `--quick` | skip the password scenarios (the Wii needs a while for the 600 000-iteration key derivation) |
| `--strategy nostr` / `mqtt` | one strategy only |
| `--both-directions` | repeat until the Wii has been the offerer *and* the answerer (peer IDs are random, the lower one offers) |
| `--public` | also run against the **public** relays with the library defaults (wss:// with certificate verification) |
| `--timeout-scale 3` | multiply every wait; the default 3 suits a Wii, raise it on a slow network |
| `--lan-ip 192.168.1.50` | pick the PC address when it has several |
| `--turn-url turn:host:3478 --turn-user u --turn-pass p` | add a **TURN-assisted** scenario (`iceTransportPolicy=relay` on both sides) |
| `--bench` | crypto and memory benchmark on the console (PBKDF2, ECDSA, SHA-256, AES-GCM, heap) and exit |
| `--manual` | do not run scenarios; keep the Wii in a room and serve a browser page, see below |
| `--debug`, `--show-lines`, `--rtc-verbose` | print the Wii's log, protocol lines, or every ICE/DTLS/SCTP packet |

A passing run ends with `ALL HARDWARE SCENARIOS PASSED` and exit code 0. On a failure the orchestrator prints what the
Wii itself reported (`peer reported:`). The Wii also appends everything to `sd:/wiistero/hwtest.log`.

### Browser ↔ Wii (the release-gate scenario with a real browser)

```sh
node run-hardware.mjs --manual                 # local relay on your LAN
node run-hardware.mjs --manual --public        # public relays instead
```

Open the printed `http://<pc>:8080/?…` URL in a browser (any machine on the LAN; the page loads unmodified
**Trystero 0.27.0** from esm.sh). Click *Join*, then use the buttons: text, JSON, binary, a 300 KB blob, ping, requests,
"ask Wii for 200 KB", "ask Wii to leave" and so on. Everything the Wii receives is echoed on screen and in the terminal.

* **STUN-only across NATs:** use `--manual --public` and open the page from a different network (for example a phone on
  mobile data). The two peers can only meet through the STUN-derived (server-reflexive) candidates.
* **TURN-assisted:** add `--turn-url turn:your.server:3478 --turn-user … --turn-pass … --relay-only`; the page fills the
  same TURN settings from the URL. A quick server: `docker run --network host coturn/coturn -n --lt-cred-mech
  --realm test -u u:p --listening-port 3478`.

### Clock

Nostr events carry a creation time and Trystero peers subscribe with `since: now`, so a clock that is hours off makes
the Wii invisible. The orchestrator prints a note when the console clock is off by more than 30 s (normal, because of
the missing timezone). Wiistero corrects this by itself using the HTTP `Date` header of the relay connection
(`ClockConfig::syncFromRelays`, on by default) and logs `clock corrected by N s`. Relays that omit that header need
`WiisteroConfig::clock.offsetSeconds`; `--fix-clock` tests that path.

## Troubleshooting

| Symptom | Likely cause |
| --- | --- |
| Wii shows `Missing sd:/wiistero/hwtest.ini` | the file is missing or misnamed (check for `hwtest.ini.txt`); the screen lists what the SD card contains |
| Wii keeps printing `connect failed` | wrong `host=`, PC firewall, or the PC and Wii are on different subnets / Wi-Fi client isolation |
| agent connects, scenario times out before `SELF` | the PC's firewall blocks the Wii from the relay port; allow `node` on private networks |
| `RELAY … connected` but no peer joins | clock far off and the relay does not send a `Date` header (use `--fix-clock` or `clock.offsetSeconds`) |
| `peer-connect-failed … configure TURN` | the two devices cannot reach each other over UDP (AP isolation, VPN); try the same Wi-Fi band/network, or TURN |
| `--public` scenarios fail with `relay-failed` | missing/old `cacert.pem`, or the console clock is years off (certificate validity) |
| Wii shows a red exception screen | note the `PC`/`LR` lines and report them; `docs/wii.md` explains how to symbolize them |

## Release-gate checklist

Record the results of your run (copy into the pull request / release notes):

- [ ] `nostr` scenarios pass (trickle, non-trickle, password), both offer directions (`--both-directions`)
- [ ] `mqtt` scenarios pass (same set)
- [ ] `--public` passes (default relays, wss:// verification, no `verifyPeer=false`)
- [ ] browser ↔ Wii on the LAN (`--manual`)
- [ ] STUN-only across two networks (`--manual --public`)
- [ ] TURN-assisted (`--turn-url … --relay-only`)
- [ ] `--bench`: record `pbkdf2_600k_ms` (drives the "use a password room?" advice) and the heap figures
- [ ] a 10-minute soak: leave `--manual` running, confirm nothing crashed and memory (`--bench` after) did not grow

## Building the test app

With devkitPPC (devkitPro `wii-dev`) installed, in this repository:

```sh
export DEVKITPRO=/opt/devkitpro
cmake -S . -B build-wii -DCMAKE_TOOLCHAIN_FILE=toolchains/WiiToolchain.cmake
cmake --build build-wii -j
# result: build-wii/tests/hardware/boot.dol
```

Without a local toolchain use the Docker image CI uses:
`docker run --rm -v "$PWD":/src -w /src devkitpro/devkitppc sh -c "cmake … && cmake --build build-wii"`. The scripted scenarios
(`agent.hpp`) come from the Wiistero core, fetched at the tag in `core.lock` (or `-DWIISTERO_CORE_DIR=<checkout>`).

## Running it without a console

The identical code runs in other places, which is what CI and development use:

* **Desktop agent** (`wiistero_hwtest_agent`, built from the Wiistero core repository's normal build): rehearses the whole orchestrator
  protocol. `node run-hardware.mjs --lan-ip 127.0.0.1` in one terminal, `build/tests/hardware/wiistero_hwtest_agent
  --host 127.0.0.1` in another (both in the core repository).
* **Dolphin**: boots the real PowerPC `boot.dol`. Use a FAT32 SD image containing `wiistero/hwtest.ini` with
  `host=127.0.0.1` (Dolphin's emulated network reaches host sockets directly) and start Dolphin with the `.dol`.
  Dolphin can also build the SD card from a folder (`WiiSDCardEnableFolderSync`, folder `Load/WiiSDSync`).
* **Nintendo 3DS** (`tests/hardware/3ds_main.cpp`, built by the `toolchains/3DSToolchain.cmake` configuration,
  result `build-3ds/tests/hardware/wiistero_hwtest_3ds.3dsx`): copy it to `sdmc:/3ds/`, put `host=` / `port=`
  in `sdmc:/3ds/wiistero/hwtest.ini` (and `cacert.pem` next to it for `--public`), run the orchestrator as above and start
  the app from the Homebrew Launcher, or in the **Azahar** emulator (`azahar.exe wiistero_hwtest_3ds.3dsx` with
  `host=127.0.0.1`; its `sdmc:` is the `sdmc/` folder of Azahar's user directory). Press START to exit. The 3DS agent
  announces itself as `3ds`; see [3ds.md](3ds.md).
* **Nintendo Wii U** (`tests/hardware/wiiu_main.cpp`, built by the `toolchains/WiiUToolchain.cmake` configuration, result
  `build-wiiu/tests/hardware/wiistero_hwtest_wiiu.rpx` and `.wuhb`): on a console copy the `.wuhb` to `sd:/wiiu/apps/wiistero-hwtest/`
  (Aroma; the `wiistero-hwtest-wiiu` CI artifact has the whole SD layout, `tests/hardware/sd-template-wiiu/`), put `host=` / `port=` in
  `sd:/wiistero/hwtest.ini` (and `cacert.pem` next to it for `--public`), run the orchestrator as above and start the app. In the **Cemu**
  emulator run `Cemu.exe -g wiistero_hwtest_wiiu.rpx` with `host=127.0.0.1`; its SD card is the `sdcard` folder of Cemu's user data
  directory. HOME exits. The Wii U agent announces itself as `wiiu`; see [wiiu.md](wiiu.md).

## Evidence from the emulator

See [wii.md](wii.md#what-has-been-verified).
