#!/usr/bin/env python3
"""The build contract's profile: check_build.py's board tables against CI's matrix and ci-arduino's filters, its
source rules and the selections they make through agentrc's arduino_build.py, its dependencies and its
VID:PID adapter. The mechanics (compiles, provenance, images, the HIL record) are agentrc's and tested there. Nothing
is compiled; a real build is evidence only from a run of the script itself."""
import contextlib
import io
import json
import os
import re
import runpy
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / '.claude' / 'skills' / 'build' / 'scripts'))
import check_build as cb  # noqa: E402

eng = cb.engine()   # agentrc's arduino_build bound to this profile: a missing agentrc fails here


def run_main(argv):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        try:
            code = cb.main(argv)
        except SystemExit as e:
            code = e.code
    return code, json.loads(out.getvalue().strip().splitlines()[-1])


class Tables(unittest.TestCase):
    def test_representatives_and_families_name_known_boards(self):
        for family, boards in cb.REPRESENTATIVES.items():
            for b in boards:
                self.assertEqual(cb.BOARDS[b]['family'], family)
        self.assertEqual(set(cb.PORTABLE_FAMILY.values()), set(cb.REPRESENTATIVES))
        ports = {d.name for d in (ROOT / 'src/arduino/ports').iterdir() if d.is_dir()}
        self.assertEqual(ports - set(cb.REPRESENTATIVES), {'stm32'})   # no CI platform builds it: uncovered

    def test_ci_matrix_is_in_the_table(self):
        wf = (ROOT / '.github/workflows/githubci.yml').read_text()
        matrix = [ln.strip().strip("-' ") for ln in wf.split('arduino-platform:')[1].split('steps:')[0].splitlines()
                  if ln.strip().startswith('- ')]
        self.assertTrue(matrix)
        for platform in matrix:
            self.assertIn(platform, cb.BOARDS)

    def test_legacy_filter_selects_every_ch32_board(self):
        select_boards = runpy.run_path(str(ROOT / 'tools/build_all.py'))['select_boards']
        expected = {name: b['fqbn'] for name, b in cb.BOARDS.items() if b['family'] == 'ch32'}
        for query in ('ch32', 'CH32'):
            self.assertEqual(dict(select_boards(query)), expected)

    def test_ch32_checkout_guard_requires_the_selected_vendor(self):
        wf = (ROOT / '.github/workflows/githubci.yml').read_text()
        step = re.search(r"^    - name: Check the CH32 core built this checkout's TinyUSB\n(.*?)(?=^ {0,4}\S|\Z)",
                         wf, re.M | re.S)
        self.assertIsNotNone(step)
        self.assertIn("matrix.arduino-platform == 'CH32V20x_EVT' && 'WCH' || 'ch32-community'", step[1])
        script = '\n'.join(line[8:] for line in step[1].split('      run: |\n', 1)[1].splitlines())
        for vendor in ('WCH', 'ch32-community'):
            for layout in ('valid', 'missing', 'other-vendor', 'directory', 'wrong-link', 'dangling-link'):
                with self.subTest(vendor=vendor, layout=layout), tempfile.TemporaryDirectory() as temp:
                    home = Path(temp)
                    workspace = home / 'workspace with spaces'
                    workspace.mkdir()
                    installed = vendor
                    if layout == 'other-vendor':
                        installed = 'ch32-community' if vendor == 'WCH' else 'WCH'
                    library = (home / '.arduino15/packages' / installed
                               / 'hardware/ch32v/1.0/libraries/Adafruit_TinyUSB_Arduino')
                    library.parent.mkdir(parents=True)
                    if layout == 'directory':
                        library.mkdir()
                    elif layout == 'wrong-link':
                        library.symlink_to(home, target_is_directory=True)
                    elif layout == 'dangling-link':
                        library.symlink_to(home / 'missing', target_is_directory=True)
                    elif layout != 'missing':
                        library.symlink_to(workspace, target_is_directory=True)
                    result = subprocess.run(['bash', '-e', '-o', 'pipefail', '-c', script], capture_output=True,
                                            env={**os.environ, 'HOME': str(home), 'GITHUB_WORKSPACE': str(workspace),
                                                 'CH32_PACKAGE': vendor})
                    self.assertEqual(result.returncode == 0, layout == 'valid', result.stdout.decode())

    def test_dependencies_are_cis_install_list(self):
        wf = (ROOT / '.github/workflows/githubci.yml').read_text()
        libs = re.findall(r'\\"([^"\\]+)\\"', re.search(r'ARDUINO_LIBS: (.*)', wf).group(1))
        self.assertTrue(libs)
        self.assertEqual(sorted(eng.declared_dependencies()), sorted(libs))

    def test_rig_boards_have_a_span_and_filters(self):
        roster = {b['name'] for b in json.loads((ROOT / 'test/hil/ci.json').read_text())['boards']}
        self.assertEqual({b for b, v in cb.BOARDS.items() if 'span' in v}, roster)
        for name in roster:
            self.assertIn(cb.BOARDS[name]['filters'], cb.BOARDS)
            self.assertIn(eng.role(name), cb.HIL_SKETCHES)
            fixture = cb.BOARDS[name].get('fixture')
            self.assertTrue(fixture is None or (ROOT / fixture).is_file())

    def test_smoke_boards_cover_each_image_kind(self):
        flashers = {n: b['flasher']['name'] for n, b in eng.rig_roster(ROOT / 'test/hil/ci.json').items()}
        self.assertEqual(sorted(eng.IMAGE_KIND[flashers[b]] for b in cb.SMOKE_BOARDS), ['elf', 'esptool', 'hex'])

    def test_contract_files_and_tests_exist(self):
        for f in (*cb.CONTRACT_FILES, *cb.CONTRACT_TESTS.values()):
            self.assertTrue((ROOT / f).is_file(), f)
        self.assertIn('test/hil/agentrc.json', cb.CONTRACT_FILES)   # a record binds the pin
        self.assertEqual(cb.LIBRARY_NAME, re.search(r'^name=(.*)$', (ROOT / 'library.properties').read_text(),
                                                    re.M).group(1))

    def test_hil_sketches_exist_and_are_eligible_on_their_boards(self):
        for role, sketches in cb.HIL_SKETCHES.items():
            for e in sketches:
                self.assertIn(e, eng.examples())
        for b in ('raspberry_pi_pico_w', 'raspberry_pi_pico2'):
            self.assertTrue(all(eng.eligible(b, e) for e in eng.hil_sketches(b)))

    def test_every_portable_and_port_dir_is_classified(self):
        for d in (ROOT / 'src/portable').glob('*/*'):
            effect, _, _ = eng.classify(f'src/portable/{d.parent.name}/{d.name}/x.c')
            self.assertIn(effect, ('family', 'shared', 'uncovered'))


class Selection(unittest.TestCase):
    def test_rules(self):
        cases = {
            'src/arduino/ports/samd/Adafruit_TinyUSB_samd.cpp': ('family', 'samd'),
            'src/arduino/ports/stm32/x.cpp': ('uncovered', None),
            'src/portable/raspberrypi/rp2040/dcd_rp2040.c': ('family', 'rp2040'),
            'src/portable/analog/max3421/hcd_max3421.c': ('shared', None),
            'src/portable/st/stm32_fsdev/dcd.c': ('uncovered', None),
            'src/class/cdc/cdc_device.c': ('shared', None),
            'src/arduino/Adafruit_USBD_CDC.h': ('uncovered', None),
            'examples/CDC/serial_echo/serial_echo.ino': ('example', 'examples/CDC/serial_echo'),
            'examples/HID/hid_generic_inout/hid_test.py': ('example', 'examples/HID/hid_generic_inout'),
            '.claude/skills/build/scripts/check_build.py': ('tests', 'build'),
            '.claude/skills/hil-contract/scripts/hil_test.py': ('hil', None),
            'test/hil/ci.json': ('hil', None),
            'test/hil/agentrc.json': ('hil', None),
            '.claude/test/test_hil.py': ('tests', 'hil'),
            '.claude/test/test_hil_remote.py': ('tests', 'hil_remote'),
            'README.md': ('nothing', None),
            'library.properties': ('shared', None),
            '.coderabbit.yaml': ('nothing', None),
            'weird/file.c': ('uncovered', None),
        }
        for path, (effect, detail) in cases.items():
            self.assertEqual(eng.classify(path)[:2], (effect, detail), path)

    def test_family_change_builds_that_familys_representatives(self):
        sel = eng.select(['src/arduino/ports/rp2040/Adafruit_TinyUSB_rp2040.cpp'])
        self.assertEqual(set(sel['builds']), set(cb.REPRESENTATIVES['rp2040']))

    def test_ch32_port_change_builds_its_representatives(self):
        for path in ('src/arduino/ports/ch32/x.cpp', 'src/portable/wch/dcd_ch32_usbhs.c'):
            selected = eng.select([path], only_examples=['examples/CDC/serial_echo'])
            self.assertEqual(set(selected['builds']), set(cb.REPRESENTATIVES['ch32']))

    def test_community_webusb_examples_are_eligible(self):
        for example in ('webusb_rgb', 'webusb_serial'):
            sketch = f'examples/WebUSB/{example}'
            self.assertTrue(eng.eligible('ch32_community_ch32v20x_tinyusb_usbd', sketch))
            self.assertFalse(eng.eligible('CH32V20x_EVT', sketch))

    def test_shared_change_builds_every_representative(self):
        sel = eng.select(['src/device/usbd.c'], only_examples=['examples/CDC/serial_echo'])
        self.assertEqual(set(sel['builds']), {b for bs in cb.REPRESENTATIVES.values() for b in bs
                                              if eng.eligible(b, 'examples/CDC/serial_echo')})

    def test_example_change_honours_ci_filters(self):
        sel = eng.select(['examples/CDC/serial_echo/serial_echo.ino'])
        self.assertNotIn('pico_rp2040_tinyusb_host', sel['builds'])   # .skip.txt
        self.assertIn('raspberry_pi_pico', sel['builds'])
        sel = eng.select(['examples/MassStorage/msc_internal_flash_samd/msc_internal_flash_samd.ino'])
        self.assertEqual(set(sel['builds']), {'metro_m0_tinyusb'})    # .metro_m0_tinyusb.test.only
        sel = eng.select(['examples/MassStorage/msc_sdio_ch32/msc_sdio_ch32.ino'])
        self.assertEqual(set(sel['builds']), {'ch32_community_metro_ch32v407', 'ch32_community_metro_ch32v467'})

    def test_example_eligible_on_no_board_is_uncovered(self):
        sketch = 'examples/MassStorage/msc_esp32_file_browser'        # .funhouse/.magtag/.metroesp32s2.test.only
        self.assertEqual(eng.unbuildable_examples(), [sketch])
        path = f'{sketch}/msc_esp32_file_browser.ino'
        sel = eng.select([path])
        self.assertEqual(sel['builds'], {})
        self.assertEqual([u['path'] for u in sel['uncovered']], [path])

    def test_skip_txt_lines(self):
        self.assertFalse(eng.eligible('CH32V20x_EVT', 'examples/WebUSB/webusb_rgb'))
        self.assertTrue(eng.eligible('metro_m4_express', 'examples/WebUSB/webusb_rgb'))

    def test_uncovered_and_hil(self):
        sel = eng.select(['src/arduino/ports/stm32/x.cpp', 'test/hil/ci.json'], roster=['raspberry_pi_pico'])
        self.assertEqual([u['path'] for u in sel['uncovered']], ['src/arduino/ports/stm32/x.cpp'])
        self.assertEqual(sel['hil'], {'boards': ['raspberry_pi_pico'], 'full': True, 'uncovered': []})
        self.assertEqual(sel['tests'], sorted(set(cb.CONTRACT_TESTS) - {'build'}))

    def test_hil_selection_names_families_the_roster_lacks(self):
        sel = eng.select(['src/arduino/ports/nrf/x.cpp', 'src/arduino/ports/samd/y.cpp'], roster=['metro_m4_express'])
        self.assertEqual(sel['hil']['boards'], ['metro_m4_express'])
        self.assertEqual([u['family'] for u in sel['hil']['uncovered']], ['nrf'])

    def test_hil_sketch_change_selects_only_boards_of_its_role(self):
        roster = ['raspberry_pi_pico', 'raspberry_pi_pico_w', 'adafruit_metro_esp32s3']
        sel = eng.select(['examples/Host/Simple/host_device_info/host_device_info.ino'], roster=roster)
        self.assertEqual(sel['hil']['boards'], ['raspberry_pi_pico_w'])
        sel = eng.select(['examples/CDC/serial_echo/serial_echo.ino'], roster=roster)
        self.assertEqual(sel['hil']['boards'], ['adafruit_metro_esp32s3', 'raspberry_pi_pico'])

    def test_hil_workflow_and_ci_scripts_run_the_battery_on_every_board(self):
        roster = ['raspberry_pi_pico', 'metro_m4_express']
        for path in (cb.HIL_WORKFLOW, '.claude/skills/hil-contract/scripts/hil_ci.py',
                     '.claude/skills/hil-contract/scripts/hil_workflow.py'):
            sel = eng.select([path], roster=roster)
            self.assertEqual((sel['hil']['full'], sel['hil']['boards']), (True, sorted(roster)), path)
            self.assertEqual(sel['tests'], sorted(set(cb.CONTRACT_TESTS) - {'build'}), path)
        for path in (cb.REPORT_WORKFLOW, '.github/workflows/githubci.yml'):
            self.assertEqual(eng.select([path], roster=roster)['hil']['boards'], [], path)
        self.assertEqual(eng.select([cb.REPORT_WORKFLOW])['tests'], ['hil_workflow'])

    def test_build_contract_change_smoke_builds_each_image_kind(self):
        sel = eng.select(['.claude/skills/build/scripts/check_build.py'])
        self.assertEqual(sel['builds'], {b: ['examples/CDC/serial_echo'] for b in
                                         ('adafruit_metro_esp32s3', 'metro_m4_express', 'raspberry_pi_pico')})

    def test_select_only_exit_and_shape(self):
        code, out = run_main(['--select-only', '--scope', 'README.md'])
        self.assertEqual(code, 0)
        self.assertEqual(out['build']['builds'], {})
        code, out = run_main(['--select-only', '--scope', 'test/hil/ci.json', '--hil-config',
                              str(ROOT / 'test/hil/ci.json')])
        self.assertEqual((code, out['hil']['full']), (0, True))

    def test_an_unavailable_agentrc_names_its_remedy(self):
        with mock.patch.object(cb, 'E', None), \
                mock.patch.object(cb.agentrc_pin, 'identity',
                                  side_effect=cb.agentrc_pin.PinError('gone', 'install it')):
            code, out = run_main(['--select-only', '--scope', 'README.md'])
        self.assertEqual((code, out['error'], out['remedy']), (2, 'gone', 'install it'))


class VidPid(unittest.TestCase):
    def test_vid_pid_from_the_library_compile_command(self):
        def ids(*flags):
            with tempfile.TemporaryDirectory() as d:
                (Path(d) / 'compile_commands.json').write_text(json.dumps([
                    {'file': '/x/core.cpp', 'arguments': ['-DUSB_VID=0x1111']},
                    {'file': '/lib/src/arduino/Adafruit_USBD_Device.cpp', 'arguments': ['g++', *flags]}]))
                return cb.vid_pid(d)
        self.assertEqual(ids('-DUSB_VID=0x239A', '-DUSB_PID=0x8020'), '239a:8020')      # samd
        self.assertEqual(ids('-DUSBD_VID=0x2e8a', '-DUSBD_PID=0x000a'), '2e8a:000a')    # rp2040: the core's USBD_VID/USBD_PID
        self.assertEqual(ids('-DBOARD_VENDORID=0x2341', '-DBOARD_PRODUCTID=0x005e'), '2341:005e')
        self.assertEqual(ids('-DUSBD_VID=0x2e8aU', '-DUSBD_PID=0x000aul'), '2e8a:000a')  # C++ literal suffixes
        with tempfile.TemporaryDirectory() as d:
            self.assertIsNone(cb.vid_pid(d))
        with tempfile.TemporaryDirectory() as v:
            variant = Path(v) / 'variants/esp32s3'
            variant.mkdir(parents=True)
            (variant / 'pins_arduino.h').write_text('#define USB_VID 0x303a\n#define USB_PID 0x1001\n')
            self.assertEqual(ids('-DARDUINO_ARCH_ESP32', f'-I{variant}'), '303a:1001')
            self.assertEqual(ids(f'-I{variant}'), '239a:cafe')   # only ESP32 builds take the variant's
            spaced = Path(v) / 'my core/variants/esp32s3'
            spaced.mkdir(parents=True)
            (spaced / 'pins_arduino.h').write_text((variant / 'pins_arduino.h').read_text())
            self.assertEqual(ids('-DARDUINO_ARCH_ESP32', f'-I{spaced}'), '303a:1001')
            with tempfile.TemporaryDirectory() as d:
                (Path(d) / 'compile_commands.json').write_text(json.dumps([
                    {'file': '/lib/src/arduino/Adafruit_USBD_Device.cpp',
                     'command': f'g++ -DARDUINO_ARCH_ESP32 "-I{spaced}" -c x.cpp'}]))
                self.assertEqual(cb.vid_pid(d), '303a:1001')
            (variant / 'pins_arduino.h').write_text('#define LED_BUILTIN 2\n')
            self.assertEqual(ids('-DARDUINO_ARCH_ESP32', f'-I{variant}'), '239a:cafe')   # esp32p4: fallback


@unittest.skipUnless(shutil.which('cc'), 'needs a C preprocessor')
class VidPidSource(unittest.TestCase):
    """The real #ifndef USB_VID/USB_PID block of Adafruit_USBD_Device.cpp, run through the preprocessor."""

    def ids(self, *defs):
        src = (ROOT / 'src/arduino/Adafruit_USBD_Device.cpp').read_text()
        block = src[src.index('#ifndef USB_VID'):src.index('#ifndef USB_MANUFACTURER')]
        out = subprocess.run(['cc', '-E', '-P', '-x', 'c', *[f'-D{d}' for d in defs], '-'], input=block + 'USB_VID USB_PID\n',
                             capture_output=True, text=True, check=True).stdout.split()
        return tuple(int(v, 16) for v in out[-2:])

    def test_precedence(self):
        self.assertEqual(self.ids(), (0x239a, 0xcafe))
        self.assertEqual(self.ids('BOARD_VENDORID=0x2341', 'BOARD_PRODUCTID=0x5e'), (0x2341, 0x5e))
        self.assertEqual(self.ids('USBD_VID=0x2e8a', 'USBD_PID=0xa', 'BOARD_VENDORID=0x2341', 'BOARD_PRODUCTID=0x5e'),
                         (0x2e8a, 0xa))
        self.assertEqual(self.ids('USB_VID=0x239a', 'USB_PID=0x8020', 'USBD_VID=0x2e8a', 'USBD_PID=0xa'), (0x239a, 0x8020))


if __name__ == '__main__':
    unittest.main()
