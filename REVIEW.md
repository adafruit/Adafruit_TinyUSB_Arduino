# Review policy

pr-review reads this file from the PR's base branch, never the PR's own copy.

## Dimensions

- correctness: logic, error and edge paths, state machines, resource lifetime, descriptor and endpoint allocation
- concurrency: interrupt and thread safety, the TinyUSB task vs the Arduino loop and ISRs, shared buffers, ordering,
  reentrancy
- hardware conformance: register use against the reference manual, datasheet and errata through the read-doc skill
- API, compatibility and conventions: public API and configuration, backward compatibility, core integration (built-in
  vs polling cores, the ESP32 exceptions, headers the cores bundle), examples and docs kept in step, the repository's
  conventions (clang-format on the library's own C/C++, not the examples or vendored TinyUSB, line endings kept)

## What counts as a defect

- A descriptor or string written into the device's fixed buffers, or a host-requested string index used, without a
  bound.
- A stack call from a context its port does not support, or made without the guard its port uses.
- A port that breaks the core-integration split: built-in cores (SAMD, nRF, RP2040 except on mbed, CH32) initialise and
  service the stack through `TinyUSB_Device_*`; polling cores (`TINYUSB_NEED_POLLING_TASK`: STM32, mbed RP2040) rely on
  the sketch's `TinyUSBDevice.begin()` and `TinyUSBDevice.task()`; the ESP32 core owns init, task and CDC. Ports may
  also run the task themselves: nRF from its RTOS task, RP2040 (mbed too) from a soft IRQ under `__usb_mutex`, STM32 and
  CH32 from their `yield()`.
- A declaration a bundling core (RP2040, SAMD) relies on changed without a matching core update.
- A vendored TinyUSB file edited here rather than synced from upstream, or a sync that drops the one local change,
  `src/tusb_option.h`'s ESP32 branch.
- A public API or config macro changed without the examples, their ci-arduino filter files and the docs that use it.
- A `PLATFORMIO` guard or `library.json` entry dropped as unused: no build here exercises the users they serve.

## Evidence

Every finding names `file:line` and a concrete trigger, the inputs or state that reach it, with its consequence.
A hardware claim cites the document and section read through `read-doc`; a lookup that could not run is pending.
A finding with no reproducible path, or a hardware claim no document confirms, is low confidence, and its comment asks
rather than asserts.

## Leave to CI

Do not repeat what CI and pre-commit already report (build, test, HIL, doxygen, formatting and spelling failures); a
cause you verified independently is still a finding. Report what they cannot see: the cores' bundled headers, ports no
CI platform builds, families no roster board tests, and PlatformIO users.

## Limits

- nits: 5
