/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2026 Ha Thach (tinyusb.org) for Adafruit Industries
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

// TinyUSB's Pico OSAL, with each mutex lock and unlock counted per core: the
// USB task IRQ, which runs tud_task(), defers it while a thread on its core
// holds a TinyUSB mutex, instead of preempting that thread and spinning on the
// mutex forever (hathach/tinyusb#4595)

#ifndef TUSB_OS_RP2040_H_
#define TUSB_OS_RP2040_H_

#define osal_mutex_lock osal_pico_mutex_lock
#define osal_mutex_unlock osal_pico_mutex_unlock
#include "osal/osal_pico.h"
#undef osal_mutex_lock
#undef osal_mutex_unlock

#ifdef __cplusplus
extern "C" {
#endif

// Adafruit_TinyUSB_rp2040.cpp
void TinyUSB_Port_MutexEnter(void);
void TinyUSB_Port_MutexLeave(void);

#ifdef __cplusplus
}
#endif

TU_ATTR_ALWAYS_INLINE static inline bool osal_mutex_lock(osal_mutex_t mutex_hdl,
                                                         uint32_t msec) {
  TinyUSB_Port_MutexEnter();
  // every TinyUSB caller waits forever: skip the deadline arithmetic
  if (msec == OSAL_TIMEOUT_WAIT_FOREVER) {
    mutex_enter_blocking(mutex_hdl);
    return true;
  }
  const bool locked = osal_pico_mutex_lock(mutex_hdl, msec);
  if (!locked) {
    TinyUSB_Port_MutexLeave();
  }
  return locked;
}

TU_ATTR_ALWAYS_INLINE static inline bool
osal_mutex_unlock(osal_mutex_t mutex_hdl) {
  const bool ret = osal_pico_mutex_unlock(mutex_hdl);
  TinyUSB_Port_MutexLeave();
  return ret;
}

#endif
