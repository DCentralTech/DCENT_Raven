# DCENT_Raven firmware

LoRa-mesh accessory for the Bitaxe Accessory Port (BAP). DCENT_Raven plays the
Bitaxe Turbo Touch's role: it is the **BAP host / initiator**.

## Layout

```
firmware/
  modules/dcent_raven/
    BapHost.{h,cpp}     # BAP host state machine + frame builder + RES parser
    MinerState.h        # typed snapshot of the Bitaxe state (header-only)
  test/host/
    test_bap_host.cpp   # host unit tests (no framework dependency)
```

`BapHost` is **portable, host-buildable C++17** with **no ESP-IDF / Arduino /
Meshtastic dependency** (that integration is Phase 6). It is transport-agnostic:
you give it a "write bytes" callback and feed it received bytes, and you supply a
monotonic `millis()` to `tick()`, so it runs and is fully tested with no real
UART. Phase 6 wraps it as a Meshtastic module (`RavenTelemetryModule` /
`RavenControlModule`) using the `on_telemetry` / `on_found_block` /
`on_link_change` seams.

## What it implements (Phase 5)

- **Frame builder** `$BAP,<CMD>,<PARAM>,<VALUE>*<XX>\r\n` with the NMEA XOR
  checksum over the body, and the upstream **empty-value rule**: a query frame
  OMITS the trailing comma (`$BAP,REQ,hashrate*05\r\n`), byte-faithful to a real
  Bitaxe (confirmed against `ESP-Miner/main/bap/bap_uart.c`).
- **Command + parameter tokens** matching upstream exactly (wire enum order).
- **Byte-fed RES parser** handling the param-name **asymmetry**:
  `temperature` -> `chipTemp` + `vrTemp`; `wifi` -> `wifi_ssid` / `wifi_password`
  / `wifi_rssi` / `wifi_ip` (password is parsed for liveness but never stored or
  re-broadcast); `found_block` (SUB) vs `block_found` (REQ reply) both map to the
  found-block event. Updates a typed `MinerState`.
- **Host state machine** `BOOT -> HELLO -> LINKED -> LINK_DOWN`:
  - HELLO sends the SUB burst in the Touch's order
    (`hashrate, temperature, power, fan_speed, shares, best_difficulty, wifi,
    block_height`), then `SUB found_block`, `SUB show_new_block`, then
    `REQ systemInfo`.
  - LINKED on the first RES; the device's 3 s RES pump feeds the watchdog.
  - LINK_DOWN after **12000 ms** with no RES; re-issues the HELLO on a relink
    interval and re-LINKs when a RES returns.
- **Phase-6 seams:** `on_telemetry`, `on_found_block`, `on_link_change`
  callbacks; `take_found_block_edge()`; `MinerState::res_is_fresh()` for the
  evidence-gated proof ladder.

## Build + run the host tests

Any C++17 compiler works. `MinerState.h` is header-only, so only `BapHost.cpp`
and the test need compiling.

### Linux / macOS / MSYS2 / WSL (one-liner)

```bash
cd firmware
g++ -std=c++17 -Wall -Wextra -I modules/dcent_raven \
    modules/dcent_raven/BapHost.cpp test/host/test_bap_host.cpp \
    -o /tmp/test_bap_host && /tmp/test_bap_host
```

### Windows (MSYS2 mingw64 g++)

```bash
export PATH="/c/msys64/mingw64/bin:$PATH"
cd firmware
g++ -std=c++17 -Wall -Wextra -I modules/dcent_raven \
    modules/dcent_raven/BapHost.cpp test/host/test_bap_host.cpp \
    -o build/test_bap_host.exe && ./build/test_bap_host.exe
```

### Windows (clang-cl / MSVC)

```bat
cl /std:c++17 /EHsc /I modules\dcent_raven ^
   modules\dcent_raven\BapHost.cpp test\host\test_bap_host.cpp ^
   /Fe:test_bap_host.exe && test_bap_host.exe
```

Expected output ends with:

```
113 checks, 0 failures
ALL TESTS PASSED
```

The program exits `0` on success, non-zero on the first failing check.

### Test coverage (Gate G5)

- Checksum correctness on a known frame (`BAP,REQ,hashrate` -> `*05`) + the
  empty-value no-trailing-comma rule + a tampered-checksum rejection.
- A full RES parse including the `chipTemp`/`vrTemp` and `wifi_*` asymmetry, the
  `shares` `acc/rej` split, and proof that `wifi_password` is never stored.
- The found-block rising-edge event (incl. the `block_found` REQ-reply alias).
- The SUB-burst sequence content + order (and that `hello_sequence()` matches the
  bytes actually emitted).
- The 12 s liveness LINKED -> LINK_DOWN transition + relink recovery.
- RX robustness: junk prefix + bad-checksum frame do not wedge the parser.

## OPEN ITEMS (unconfirmed / owed to HIL)

- **`fan_speed` dual unit.** Upstream emits **RPM** in `RES fan_speed`
  (`bap_subscription.c:297`, `state->...fan_rpm`), while a `SET fan_speed` takes a
  0-100 **percent**. We store the raw RES integer in `MinerState::fan_pct` and
  document the caveat; how Phase 6 should label it on the mesh (RPM vs %) is owed
  to a physical Turbo Touch / Bitaxe check.
- **HELLO order vs the Touch.** The real Touch sends its SUB burst first and
  `REQ systemInfo` last (`BAP-GT-TOUCH/main/bap_client.c`, fetched from GitHub —
  not on local disk, so taken on faith from the research brief). We match that:
  SUBs first, `REQ systemInfo` last. This is display-fidelity only and does not
  gate link liveness.
- **ACK/STA liveness.** Only `RES` feeds the 12 s watchdog (matches the Touch's
  RES-pump model). Whether a real Bitaxe sends anything else on a quiet link that
  the host should treat as liveness is owed to HIL.
- **CMD frames from the device.** We detect `CMD,mode,ap_mode` (unprovisioned)
  and set `MinerState::ap_mode`; whether any other `CMD` is emitted by a Bitaxe to
  an accessory is unconfirmed.
- This phase is host-only; on-wire/on-air behavior is Phase 6/7 and
  operator/hardware-gated.
