---
name: hil-contract
description: The Adafruit TinyUSB Arduino HIL contract, under agentrc's `hil` rules. Use when running the Arduino HIL battery on rig boards (Raspberry Pi Pico, Pico W, Pico 2, Adafruit Fruit Jam, Metro M4, Metro ESP32-S3, ESP32-P4 Function EV), when a HIL run fails, hangs or reports a board locked, when reading its report, or for a manual session (flash, GDB, console, a command) on a rig board from hw-validator or hw-debugger.
---

# HIL contract

Read agentrc's `hil` skill first; this page supplies its contract sections. The mechanics are agentrc's `arduino`
skill (`arduino_hil.py`, `arduino_remote.py`); the battery, the host step and the roster
checks are this library's (`hil_test.py`). The battery runs by hand (Execution) and in CI on pull requests (CI).
Scripts, all in `scripts/`:

- `hil_test.py`: the harness on the host with the boards.
- `hil_remote.py`: drives the harness on ci.lan from the dev PC that built the firmware.
- `hil_ci.py`: CI's setup and packed tree per board on a hosted runner, and the battery over them on the rig (agentrc
  `arduino_ci.py`).
- `hil_workflow.py`: the CI workflows' selection, build status, and the PR report, rendered through agentrc's `hil`
  skill's `gh_pr_comment.py`, which `hil_comment.yml` also runs for the PR, the rig attempt and the sticky post,
  freshness checked.
- `agentrc_pin.py`: which agentrc both load their shared scripts from: the installed one
  (`${AGENTRC_DIR:-$HOME/.claude}`) on a dev PC, never fetched; in CI the commit `test/hil/agentrc.json` pins; on the
  rig, the copy `hil_remote.py` staged.

Each script's docstring has its full usage.

```bash
H=.claude/skills/hil-contract/scripts
python3 $H/agentrc_pin.py check            # the agentrc a run would load, validated; its root
```

## Hosts/rosters

| Host           | How to tell                          | Roster                                                       |
|----------------|--------------------------------------|--------------------------------------------------------------|
| ci.lan         | the HIL farm; reached over ssh       | `test/hil/ci.json` (tracked)                                 |
| a dev PC       | a board on this PC's USB             | `test/hil/local.json` (ignored; copy `local.example.json`)   |

ci.lan has no arduino-cli and no checkout of this library: firmware is built on the dev PC and staged by
`hil_remote.py`. On a dev PC without `test/hil/local.json`, ask the user for one; an agent that cannot ask returns
each requested board not-run naming the missing file.

A roster entry:

- `name`: the board's `check_build.py` rig name, which must be its name in agentrc's board registry: its lock name,
  so this harness and tinyusb's exclude each other on a shared board.
- `uid`: the DUT's USB serial under Arduino firmware (Limits, commissioning), at whatever bus port it enumerates; for
  a host board, the board's tinyusb farm id, unused here. Never a bus port (agentrc's `arduino` skill).
- `probe`: the serial of the debug probe wired to the board (esptool: its USB-UART bridge's; openocd_esp: the chip's
  USB-Serial/JTAG or its FTDI JTAG adapter's), its key in agentrc's board registry (`skills/hil/boards.json`), which
  supplies the flasher. A dev PC's unregistered board carries its own `flasher` instead (the `hil` skill's Flashers:
  `openocd`, `jlink`, `esptool` or `openocd_esp` here).
- `debug.openocd`: the openocd config the GDB session uses. A registered board whose registry entry has a `debug`
  takes it from there and its roster entry keeps none (a differing copy is refused as drift). With `debug.tool`
  `openocd-esp32`, a config agentrc's `arduino` skill admits (ESP debug route: the chip's USB-Serial/JTAG or an FTDI
  board cfg) and `debug.uid` its adapter's serial, no `vid_pid`. The harness finds the one device with that serial at
  launch and passes its bus-port as openocd's `adapter usb location`.
  No `debug`: no GDB route.
- `arduino.tests`: the tests the battery runs, all of the board's role (device or host, the build contract's board
  table). The devices wired to a host board's USB port are agentrc's board registry's `dev_attached` (the `hil`
  skill's Board registry), resolved into the entry by `probe`, and a registered board's come only from there: its
  roster entry keeps no copy, refused where the registry lists none for it. A board without a registered `probe`
  lists its own top-level `dev_attached` instead: each device a lowercase `vid_pid` `vvvv:pppp` and an optional
  `serial`, a host board needing at least one with a serial.

ci.lan is shared: tinyusb (`test/hil/tinyusb.json`) and tinyuf2 (`test/hil/ci.json`), among others, have rosters there.
This contract performs no rig-wide operation (hub power, port cycle, controller rebind).

**Farm check.** There is no launcher of its own: these boards are tinyusb farm boards, so use tinyusb's:
`ssh ci.lan 'cd ~/code/tinyusb && python3 test/hil/helper/hil_farm_check.py -b <board>...'` with the roster's board
names.

## Selection

A fixed battery per board, the roster's `arduino.tests`. Device boards (USB to this host):

- `cdc_echo`: `serial_echo` echoes random payloads upper-cased.
- `cdc_dtr`: `serial_echo` streams echoes while DTR toggles 500 times, then passes `cdc_echo`: the USB task IRQ must
  not wedge on a TinyUSB mutex the sketch's write holds on the same core (hathach/tinyusb#4595).
- `hid_inout`: `hid_generic_inout` echoes a 64-byte report over hidraw.
- `msc_ramdisk`: `msc_ramdisk`'s 8 KiB disk reads back with its FAT12 `README.TXT`.

Host boards (Pico W, Pico 2: devices wired to their USB port):

- `host_device_info`: `examples/Host/Simple/host_device_info` on the native host reports every attached device that
  has a serial, VID:PID and serial, on the console (the probe's VCOM, Serial1), opened before the flash so the boot's
  enumeration is kept. Descriptor-level coverage: no transfer to the devices.

`-t` narrows the tests (each board runs those of its role) and `-b` the boards. The PR-scoped selector is the build
contract's:

```bash
python3 .claude/skills/build/scripts/check_build.py --select-only --base origin/master --hil-config test/hil/ci.json
```

Its `hil.boards` are the roster boards to run, `hil.full` means the harness or a roster changed (every board), and
`hil.uncovered` names each MCU family the change reaches with no board on that roster: report those uncovered, never
pass.

## Build

Each run board needs a clean HIL record at HEAD, which binds the run to its firmware (build skill, "A HIL record"):

```bash
python3 .claude/skills/build/scripts/check_build.py --board <board> --shared --record build/hil/<board>.build.json \
  --hil-config <roster>
```

The harness admits a record only when:

- it is for that board and the roster's sha256;
- it was built at the checkout's HEAD on a clean tree, or the staged manifest's head on a rig;
- every image hashes as recorded.

A record carries the image its flasher writes: the ELF for openocd, the HEX for J-Link, and for esptool and
openocd_esp the ESP core's `flash_args` with every image it names (`boot_app0.bin` snapshotted from the core) at its
offset. The battery and the restore take clean records only. A manual flash or GDB
session also takes an experimental record (`--experimental`, same HEAD, a dirty tree allowed, its diff saved beside
it).

## Execution

Budgets: a flash 120 s, a verify or reset session 60 s, re-enumeration 20 s, a test 30 s, a console capture 120 s,
a board 900 s, plus 175 s per test and restore on an openocd_esp board and 120 s on one with a base image. A test
starts only when its worst case plus one restore still fits the board budget. Boards run one after another.

**On ci.lan, from the dev PC** (records built first):

```bash
python3 $H/hil_remote.py run --run-id <id> [-b BOARD]... [-t TEST]...
python3 $H/hil_remote.py wait <id> --timeout 570    # repeat while it exits 3
python3 $H/hil_test.py report .hil-remote/<id>/hil-run
```

- `run` refuses a dirty tree, a missing or stale record and an image that no longer matches. It then stages into a
  create-only attempt `~/hil-remote/adafruit-tinyusb-arduino/<id>`: the harness, roster and records, the agentrc
  files the harness loads (under `agentrc/`), and `manifest.json` pinning each by digest.
- The battery is launched detached (`hil_test.py run --staged manifest.json`), so a dropped ssh does not stop it.
- A run id is used once; a retry takes a new one.
- `wait` exits 0 done (collected into `.hil-remote/<id>/`), 3 still running, 4 dead, 5 inconclusive.
- `collect <id>` fetches what the attempt has at any time; its collection is `complete` only once the run is done.
- Completion is the attempt's done record plus `hil-run/hil_report.json`.

**On the dev PC with the board:** `python3 $H/hil_test.py run [-b BOARD]... [-t TEST]... test/hil/local.json`
(report under `build/hil-run/<timestamp>/`).

**A manual session** (hw-validator, hw-debugger) on a ci.lan board:

```bash
python3 $H/hil_remote.py session open --run-id <id> -b <board>      # stages the clean record, takes the hold
python3 $H/hil_remote.py session stage <id> <record>...             # prints the --bundle/--build-record to use
python3 $H/hil_remote.py session exec <id> flash --bundle B --build-record R --sketch S
python3 $H/hil_remote.py session exec <id> gdb --bundle B --build-record R --sketch S --ex 'bt' [--ex ...]
python3 $H/hil_remote.py session exec <id> console [--seconds S] [--reset]   # the board's console to a log
python3 $H/hil_remote.py session exec <id> check --bundle B --build-record R [--test T]   # a device test, no flash
# the clean record session open staged: --bundle bundles/restore --build-record build/hil/<board>.build.json
python3 $H/hil_remote.py session exec <id> exec [--timeout S] -- <argv>   # a command on the rig, in the tree
python3 $H/hil_remote.py session close <id>                         # restore the board's sketch, then release
```

- `gdb` runs `gdb-multiarch -batch` over `target extended-remote | openocd ... -c "gdb port pipe"`, with the roster's
  `debug.openocd` pinned to the board's probe. The attach halts the target; it resumes when the gdb connection closes,
  at gdb's exit, not at `detach` (in extended-remote gdb stays connected), so an `--ex` after `detach` still sees it
  halted: check the firmware after the session. The session's end runs `resume` (on the RP2040 and RP2350
  after polling both cores, or core1 stays halted). Breakpoints are hardware ones, and there is no flash `load`:
  reflash with `flash`. The
  ESP boards go through `openocd-esp32` (the P4 on its USB-Serial/JTAG, the Metro ESP32-S3 on its FTDI JTAG adapter),
  built by agentrc's `hil_openocd_esp` checks, with `ESP_FLASH_SIZE 0` so the attach does not reset a memory-protected
  app.
- `console` captures the board's console for `--seconds` into `console.log` (its tail in the JSON), with `console.times`
  holding one JSON line per chunk (`t`, its capture time after the open, not the wire time) and the reset's mark: the
  CMSIS-DAP probe's VCOM (the target's UART0), or an esptool board's USB-UART bridge (UART0: the ESP boot log); an
  openocd_esp or J-Link board (`metro_m4_express`) has none. `--reset` resets with the console open: through the
  probe, or on an esptool board esptool's hard reset on the open bridge's RTS/DTR lines (EN low 100 ms), so the ROM
  banner is kept. A serial error
  ends the capture with what was read and fails the command. Never run it while a flash holds the bridge: one session
  command at a time sees to that.
- `check` runs a device test (`--test`, default `cdc_echo`) against the firmware as it runs, without flashing: the one
  DUT enumerated with the record's VID:PID for that test's sketch. Use it after a GDB session or a reset; it shows the
  function works, not which image is flashed nor every core's state (a halted RP2040 core1 leaves Arduino's
  single-core firmware echoing). On an RP2040 or RP2350 board a reset you run yourself (`exec`, a gdb `monitor
  reset`) without the harness's detach leaves the host holding a dead enumeration, so `check` then fails while the
  firmware runs; `flash`, `restore` and `console --reset` detach first. Host boards refuse it: read their console.
- `flash` and `check` name the DUT they chose by bus-port and devnum; `flash` adds `after`, the seconds from the flash's
  end to a stable enumeration (the 1 s hold included).
- A refused `session open` (the board is held) prints the holder and leaves its attempt dir unused. Within the
  lock-wait budget, retry `session open` with a new run id; never wait on a recovery blocker.
- Each command and child is bounded (`exec`/`gdb` `--timeout` at most 600 s) and runs through agentrc's
  `run_tracked`.
- One session command runs at a time per tree and board. It ignores SIGHUP; SIGTERM ends it as SIGINT does, its
  child ended or recorded pending.
- Each command's JSON is the last stdout line and `result.json` in its `build/hil-manual/<board>-<cmd>-<time>/`;
  `gdb` and `exec` keep the last 4000 characters of the child's output there, the whole of it in that dir's `hil.log`.
- On a dev PC the same commands are `hil_test.py flash|gdb|console|check|exec|restore -b B --under-hold <reason> ...
  ROSTER`,
  under
  `hil_test.py lock hold B --reason <reason>`.

## CI

`.github/workflows/hil.yml` runs the battery on every pull request and on a `workflow_dispatch` naming roster boards;
`hil_comment.yml`, from the default branch, runs it for a fork's pull request and posts the sticky report.

- `select` takes the PR-scoped selector's boards (Selection) against `HEAD^1`, the merge commit's base, keeping
  `hil.uncovered` and `build.uncovered`; none outside adafruit/Adafruit_TinyUSB_Arduino.
- `hil-build`, one hosted leg per board, sets up as adafruit/ci-arduino does (its `actions_install.sh`, `ARDUINO_LIBS`,
  then `hil_ci.py setup`: its `install_library_deps()` and `install_platform()` for the board's CI platform): the
  latest arduino-cli, cores and libraries, nothing pinned. It builds the clean record (Build) and packs it with the
  harness (`hil_ci.py pack`, the tree `hil_remote.py` would stage), and uploads its outcome and versions.
- `hil-run` on ci.lan's `arduino-tinyusb` runner admits each board's packed tree (this run, head and board; every file
  pinned by its manifest; this checkout's roster) and runs the battery in it, one board at a time: a locked board is
  admitted again once its lock reads free, up to 600 s, a fail is retried once (a passing retry is flaky), and
  no attempt starts past the 60 min deadline. Its state dir,
  `_work/Adafruit_TinyUSB_Arduino/hil-state/<run id>-<attempt>/` on ci.lan, keeps
  each board's tree (`<board>/tree`, the attempt dir Recovery runs in) and every attempt's report and log
  (`<board>/run-<n>`); `summary.json` there is what the report shows.
  The battery step ends by rendering that report, the same Markdown the PR comment shows, into its own log (the step
  a failed job opens on) and onto the run's summary page, keeping the battery's exit. Every run reads without its
  JSON, those `hil-comment` does not post included.
- A fork's pull request skips `hil-run`, whose admission checks consistency, not trust. `hil_comment.yml`'s
  `hil-run-fork` tests its firmware from a default-branch checkout (`hil_ci.py run --firmware-only`; agentrc's `hil`
  skill, Fork pull requests) on the boards of its selection that this roster has. The state dir is named for that
  workflow's run, and a rerun repeats the whole selection. A change to the harness itself is tested from a branch of
  this repository.
- `hil-comment` posts only the newest attempt of the PR head's newest run. A board's row shows its build, verdict, each
  test, the restore, the time and the core that built it; uncovered families and paths are listed, never passed. A
  board whose core's bundled copy of library headers differs from the checkout gets a note naming them (Limits).

## Reservation

The lock helper is `hil_test.py lock (hold|release|status) ...`, agentrc's `hil_lock.py`, with lock dir
`/tmp/tinyusb-hil-locks`.

- `hil_test.py run` and `commission` lock each board themselves (reason `hil_test.py`, `hil_test.py commission`):
  never pre-hold for them. Their lock ends with them, whatever the outcome: a cleanup they could not prove (a failed
  restore, a child not proven ended) is logged in the board's cleanup log (agentrc `hil` Board locks) and the board
  released; the next run on the board, of any project, reports it (`previousCleanupFailure`). SIGTERM aborts them as
  SIGINT does (exit 4).
- A manual session holds the board under a reason unique to its attempt, `arduino-hil session <attempt dir> <token>`.
  Every session command checks that hold; commands under one hold run one at a time through its session mutex, and
  each refuses while another process uses the board's probe (agentrc's `arduino` Busy check).
- Cleanup state is the board's restoration sketch flashed and checked (device boards: `serial_echo` echoing; host
  boards: `host_device_info` reporting every attached device with a serial), every child proven ended, and the hold
  released. A passing restore marks restored each open failure of the board whose children are proven ended.
- The battery restores it after each board. `session close` restores, checks and releases in one command: a restore
  that fails is logged and still releases (counted closed); only a release that fails keeps the hold. A session
  command exits 3 when the lock record shows no live holder under the session's reason; an unreadable record still
  exits 2. After a 3, run `session close`: it closes the session, its restore unconfirmed (an earlier close's answer
  lost to a dropped ssh, or a holder that died); the board's next run or session flashes its own image.

## Results

- **`hil_test.py run`** writes `hil_report.json` (schema `adafruit-tinyusb-arduino-hil`, agentrc `hil_report_core`,
  with a Markdown view) in its run dir. It prints the same body as its last stdout line.
- **Exits:** 0 every board passed, 1 a board failed or did not run (each cleaned up or untouched), 2 refused before any
  hardware access, 4 a cleanup could not be proven (logged, the board released) or the run was aborted.
- **Report rows**, one per board:
  - `ran`, `pass`, `locked`, `recoveryBlocker`, `detail`, `firmware` (the record); `probeUsers` when another process
    used the board's probe; when the board's cleanup log holds open failures, `previousCleanupFailure` (the latest)
    and, with more than one, `openCleanupFailures`; and when an older engine left a pending record, `previousPending`;
  - `tests[]`, each with `test`, `pass`, `detail`, `device` and the detach evidence;
  - `cleanup`, with `pass`, `state`, `evidence`, `released`, `receipts` and, when the board's lock did not end as its
    verdict said, `lock`.
- **Delegated output:** `hil_test.py report <run dir> [-b BOARD]...` prints `{pass, results, caveat, wedged,
  reportPath}`, each result carrying its verdict. That is the `hil-operator` reply, copied verbatim. `wedged` is the
  boards that ran with cleanup pending or unknown. A run that started nothing gets one not-run row per requested
  board.
- **Verdicts:**
  - blocker: a failed cleanup, a cleanup `pending` or `unknown`, a recovery blocker found at admission (an older
    helper's live cleanup holder), or an aborted run;
  - not-run: probe missing, board locked, record refused;
  - pass: every test passed and the restoration sketch was restored;
  - otherwise fail.
- **Retries:** the caller (the agent that asked for the run) retries a fail once under a new run id, per the `hil`
  Caller rules; `hil-operator` does not retry.

## Recovery

A failed cleanup does not hold the board: it is logged and reported, and the next passing restore on the board marks
it restored. Recovery is a separate dispatch naming the board, for:

- a blocker row (exit 4), or a `commission` that exited 4: its `build/hil-manual/commission-<board>-<time>/result.json`
  carries the receipts and stands in for the report in step 3;
- a child of a failed run still running: ending it is outside this contract: report its receipt;
- a recovery blocker at admission: an older helper's live cleanup holder (`hil_test.py lock status`), released only
  through that helper's own procedure: report it;
- a `session close` that could not release (its hold kept).

The dispatch carries the board and the failed report (or session id). No `usb-kernel-recover` rung is part of this
contract. A CI run's board is recovered on ci.lan from its state dir: the tree to run commands in is `<board>/tree`
(staged, so add `--staged manifest.json` to `restore`), from which the run dir is `../run-<n>`. For a CI run's board
only, run every command as
the runner's user, the only one who can recheck that run's receipts and then release this hold; `sudo` drops `PATH` and
`HIL_OPENOCD_ESP`, so pass them on:

```bash
ssh ci.lan 'sudo -u ghrunner-arduino-tinyusb env -C /opt/actions-runner/arduino-tinyusb/<state dir>/<board>/tree \
  PATH="$PATH" HIL_OPENOCD_ESP="$HIL_OPENOCD_ESP" \
  python3 .claude/skills/hil-contract/scripts/hil_test.py ...'
```

For any other run on ci.lan, run each command in the failed run's attempt dir
(`ssh ci.lan 'cd ~/hil-remote/adafruit-tinyusb-arduino/<id> && python3
.claude/skills/hil-contract/scripts/hil_test.py ...'`), adding `--staged manifest.json` to `restore`. On a dev PC, run
them from the checkout. When the failed tree's own harness is the defect, run the restore from a newly staged tree of
the fixed commit (a `hil_remote.py run` of the board stages one), with `--report` naming the failed run's report by
absolute path. Not for a CI run's board, whose runner cannot enter that tree: a CI run of the fixed commit that
includes the board restores it.

1. `hil_test.py lock status`.
2. `hil_test.py lock hold <board> --reason recovery-<id>`.
3. `hil_test.py restore -b <board> --build-record build/hil/<board>.build.json --under-hold recovery-<id> --report
   <run dir>/hil_report.json --release <roster>` (`--report <commission dir>/result.json` for a commission). It
   refuses while any receipt of the failed run is not proven ended, `unknown` included: stop and report that receipt.
   Exit 0 restored, 6 restore failed (logged, released): report it; 5 (not released) or any other exit: run
   `hil_test.py release -b <board> --under-hold recovery-<id>`, which refuses unless the board is held under that
   reason. Its exit 0 or 3 (`held: false`) leaves no live hold under that reason; on any other, report the hold.
   Unless `restored` is true in the restore's own JSON (its last stdout line), report the failed restore as well, even
   when that release succeeds.

A host board whose restore flashed and verified yet misses an attached device fails like any restore; nothing in this
contract power-cycles a device on a host board's port, so report that as the blocker for the human rather than
retrying.

`session close` restores from the session's own `bundles/restore/` record; its JSON is the last stdout line and
`build/hil-manual/<board>-restore-<time>/result.json` in the attempt dir. A `closed: true` close whose restore failed
(`restoreExit` 6) released the board and logged the failure: report it. A `closed: false` close could not release: run
it again, and if it stays `closed: false`, keep the hold and report.

## Limits

- **Coverage:** the battery checks three device sketches from this host's side and one host sketch's descriptor
  report on the selected boards. It covers no other example, class, core or MCU family, no host-mode transfer, and no
  ESP32 host mode (the Arduino ESP32 config's host is MAX3421). A host board's check covers only its attached
  devices with a serial: the CH340 (1a86:7523, no iSerial) on the Pico 2's port is not checked. A board whose core
  compiles its own copy of library headers (Build's `CORE_CONSUMED`) that differs from the checkout tests that mix,
  not the checkout's headers alone.
- **Host latency:** under concurrent sessions ci.lan has taken 0.4-16 s to open a DUT's CDC tty, before any request
  reached the device (usbmon, 2026-11-02). The open is not bounded by the test deadline; allow for it in any host-side
  timing claim.
- **Commissioning.** `hil_test.py commission -b <board> ROSTER` finds the DUT's serial under Arduino firmware
  (exactly one device re-enumerating across a flash and a probe reset), exiting 0 only when it matches the roster's,
  then checks the restoration sketch with `cdc_echo`. It is
  for a dev PC's board; on the farm a passing battery confirms the uid, since it finds a DUT only by that serial. Host
  boards have nothing to commission.
- **ESP32 identity:** the library's ESP32 `TinyUSB_Port_GetSerialNumber` reports the chip's factory MAC (the EUI-64
  on 802.15.4 chips), so ESP boards are named by serial like the rest. The roster's ESP uids are the MACs.
  The Metro S3 enumerates as `239a:8145`, its core variant's `USB_VID`/`USB_PID`; the P4 as `239a:cafe`.
- **ESP flashing:** both ESP boards flash through agentrc's `openocd_esp` provider: the P4 through its
  USB-Serial/JTAG (30:ED:A0:E0:C9:02, on a PHY of its own), the Metro S3 through an ESP-Prog's FTDI JTAG
  (86666369) on its pads. Neither has a console route.
- **ESP GDB:** the Metro S3 debugs over its FTDI JTAG adapter, independent of the sketch's USB; the P4's
  USB-Serial/JTAG has a PHY of its own. Both run under any image.
- **RP2040/RP2350:** a probe reset resets only the cores (RP2040 datasheet 2.4.2.9) and leaves the USB controller
  attached; the firmware's `dcd_init` then resets it without a disconnect the host sees, so the host keeps a dead
  enumeration. The harness clears `SIE_CTRL.PULLUP_EN` through the probe before each flash and console reset so the
  host sees the new image enumerate.
- **Shared VID:PID:** the library ignores the rp2040 core's board VID/PID (`Adafruit_USBD_Device.cpp`), so every RP2040
  and RP2350 board enumerates as `239a:cafe`; the harness tells boards apart by serial.
- **Metro M4 ELF:** the SAMD51 ELF's first load segment starts at 0x0 (headers and padding). Flashing the ELF, or GDB
  `load`, would write the bootloader region, so the J-Link flash writes only the HEX's runs, which lie in
  [0x4000, 0x80000). Use GDB on metro_m4_express for symbols and state, never `load`.
- **Known faults:**
  - The Fruit Jam's openocd reset-init intermittently times out (`rcp_init`, core0 halted in the bootrom NMI
    handler), failing one flash; a retry passes (2 of 36 battery flashes). Cause, supported on the rig (2026-11-02):
    `rp2350.cfg` warm-resets core0 before core1 without halting core1, whose bootrom wait loop can then take an RCP
    fault that is mirrored to core0 (RP2350 datasheet 3.6.3.3-3.6.3.4) and stalls `rcp_init` until the next session's
    reset.
  - A CMSIS-DAP flash on ci.lan once failed with `CMSIS-DAP command mismatch` (Pico W) and left core0 halted in the
    flash stub. A retry passed; reflash before judging the firmware after a failed flash.
  - On the RP2040, and on the RP2350 (Fruit Jam, 1 of 3), a GDB `continue` prints openocd SMP resume errors (core1
    sits in the bootrom). The breakpoint is still reached.
- **Missing documentation:** the Fruit Jam and Metro M4 are not in the reference library. The rig facts above rest on
  the RP2040, RP2350 and SAMD51 datasheets and observed behaviour.
