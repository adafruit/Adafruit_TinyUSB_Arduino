/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2022 Ha Thach (tinyusb.org) for Adafruit Industries
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

// ESP32 out-of-sync
#ifdef ARDUINO_ARCH_ESP32
#include "arduino/ports/esp32/tusb_config_esp32.h"
#endif

#include "tusb_option.h"

#if CFG_TUH_ENABLED && CFG_TUH_MSC

#include "Adafruit_USBH_MSC.h"
#include "tusb.h"

#if __has_include("SdFat_Adafruit_Fork.h")

Adafruit_USBH_MSC_BlockDevice::Adafruit_USBH_MSC_BlockDevice() {
  _daddr = _lun = 0;
  _busy = false;
  _io_ok = false;
  _wr_cb = NULL;
}

bool Adafruit_USBH_MSC_BlockDevice::begin(uint8_t dev_addr) {
  _daddr = dev_addr;
  return true;
}

bool Adafruit_USBH_MSC_BlockDevice::setActiveLUN(uint8_t lun) {
  _lun = lun;
  return true;
}
void Adafruit_USBH_MSC_BlockDevice::setWriteCompleteCallback(
    tuh_msc_complete_cb_t cb) {
  _wr_cb = cb;
}

void Adafruit_USBH_MSC_BlockDevice::end(void) { _daddr = _lun = 0; }

bool Adafruit_USBH_MSC_BlockDevice::mounted(void) {
  return _daddr > 0 && tuh_msc_mounted(_daddr);
}

bool Adafruit_USBH_MSC_BlockDevice::isBusy(void) { return _busy; }

bool Adafruit_USBH_MSC_BlockDevice::wait_for_io(void) {
  while (_busy) {
    // Removal closes the MSC interface without completing the pending command.
    // Release the synchronous caller instead of waiting for a missing callback.
    if (!mounted()) {
      _busy = false;
      return false;
    }
    if (tuh_task_event_ready()) {
      tuh_task();
    }
  }

  return _io_ok;
}

bool Adafruit_USBH_MSC_BlockDevice::_io_complete_cb(
    uint8_t dev_addr, tuh_msc_complete_data_t const *cb_data) {
  if (dev_addr != _daddr) {
    // something wrong occurred, maybe device removed while transferring
    return false;
  }

  switch (cb_data->cbw->command[0]) {
  case SCSI_CMD_WRITE_10:
    if (_wr_cb) {
      _wr_cb(dev_addr, cb_data);
    }
    break;
  }

  // after _wr_cb, whose own io on this device sets them too
  _io_ok = (cb_data->csw->status == MSC_CSW_STATUS_PASSED);
  _busy = false;

  return true;
}

void Adafruit_USBH_MSC_BlockDevice::_reset_complete_cb(uint8_t dev_addr,
                                                       bool success) {
  if (dev_addr != _daddr) {
    return;
  }

  _io_ok = success;
  _busy = false;
}

static bool _msc_io_complete_cb(uint8_t dev_addr,
                                tuh_msc_complete_data_t const *cb_data) {
  Adafruit_USBH_MSC_BlockDevice *sdfat_dev =
      (Adafruit_USBH_MSC_BlockDevice *)cb_data->user_arg;
  sdfat_dev->_io_complete_cb(dev_addr, cb_data);
  return true;
}

static void _msc_reset_complete_cb(uint8_t dev_addr, bool success,
                                   uintptr_t arg) {
  ((Adafruit_USBH_MSC_BlockDevice *)arg)->_reset_complete_cb(dev_addr, success);
}

// After a failed transfer TinyUSB refuses every command until a Reset Recovery
// succeeds. Run it before the next command rather than after the failed one: an
// unplugged drive is gone by then, and a failed recovery is tried again.
bool Adafruit_USBH_MSC_BlockDevice::ready_for_io(void) {
  if (!mounted()) {
    return false;
  }
  if (tuh_msc_ready(_daddr)) {
    return true;
  }

  _busy = true;
  // also refused while another command is in progress
  if (tuh_msc_reset(_daddr, _msc_reset_complete_cb, (uintptr_t)this)) {
    return wait_for_io();
  } else {
    _busy = false;
    return false;
  }
}

uint32_t Adafruit_USBH_MSC_BlockDevice::sectorCount(void) {
  return tuh_msc_get_block_count(_daddr, _lun);
}

bool Adafruit_USBH_MSC_BlockDevice::syncDevice(void) {
  // no caching
  return true;
}

bool Adafruit_USBH_MSC_BlockDevice::readSectors(uint32_t block, uint8_t *dst,
                                                size_t ns) {
  if (!ready_for_io()) {
    return false;
  }
  _busy = true;
  if (tuh_msc_read10(_daddr, _lun, dst, block, (uint16_t)ns,
                     _msc_io_complete_cb, (uintptr_t)this)) {
    return wait_for_io();
  } else {
    _busy = false;
    return false;
  }
}

bool Adafruit_USBH_MSC_BlockDevice::writeSectors(uint32_t block,
                                                 const uint8_t *src,
                                                 size_t ns) {
  if (!ready_for_io()) {
    return false;
  }
  _busy = true;
  if (tuh_msc_write10(_daddr, _lun, src, block, (uint16_t)ns,
                      _msc_io_complete_cb, (uintptr_t)this)) {
    return wait_for_io();
  } else {
    _busy = false;
    return false;
  }
}

bool Adafruit_USBH_MSC_BlockDevice::readSector(uint32_t block, uint8_t *dst) {
  return readSectors(block, dst, 1);
}

bool Adafruit_USBH_MSC_BlockDevice::writeSector(uint32_t block,
                                                const uint8_t *src) {
  return writeSectors(block, src, 1);
}

#endif

#endif
