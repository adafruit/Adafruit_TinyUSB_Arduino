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

#ifndef ADAFRUIT_USBH_MSC_H_
#define ADAFRUIT_USBH_MSC_H_

#include "tusb.h"

// define SdFat host helper class if SdFat library is available
#if __has_include("SdFat_Adafruit_Fork.h")

#include "SdFat_Adafruit_Fork.h"

class Adafruit_USBH_MSC_BlockDevice : public FsBlockDeviceInterface {
public:
  Adafruit_USBH_MSC_BlockDevice();

  bool begin(uint8_t dev_addr);
  void end(void);

  bool mounted(void);

  // Set active LUN
  bool setActiveLUN(uint8_t lun);
  // Do not read or write this object in cb: a task waiting for the write could
  // then get that result instead of its own
  void setWriteCompleteCallback(tuh_msc_complete_cb_t cb);

  //------------- SdFat v2 FsBlockDeviceInterface API -------------//
  virtual bool isBusy();
  virtual uint32_t sectorCount();
  virtual bool syncDevice();

  virtual bool readSector(uint32_t block, uint8_t *dst);
  virtual bool readSectors(uint32_t block, uint8_t *dst, size_t ns);
  virtual bool writeSector(uint32_t block, const uint8_t *src);
  virtual bool writeSectors(uint32_t block, const uint8_t *src, size_t ns);

  //------------- Internal APIs -------------//
  bool _io_complete_cb(uint8_t dev_addr,
                       tuh_msc_complete_data_t const *cb_data);
  void _reset_complete_cb(uint8_t dev_addr, bool success);

private:
  uint8_t _daddr;
  uint8_t _lun;

  // TODO use mutex to prevent race condition or atomic for better
  // implementation
  volatile bool _busy;
  volatile bool _io_ok; // result of the last command or reset

  tuh_msc_complete_cb_t _wr_cb;

  bool ready_for_io(void);
  bool wait_for_io(void);
};

#endif

#endif
