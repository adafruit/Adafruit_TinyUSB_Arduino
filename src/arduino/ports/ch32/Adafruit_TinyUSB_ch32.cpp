/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2019, hathach for Adafruit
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

#include "tusb_option.h"

#if CFG_TUD_ENABLED &&                                                         \
    (defined(ARDUINO_ARCH_CH32) || defined(CH32V20x) || defined(CH32V30x))

#include "Arduino.h"
#include "arduino/Adafruit_USBD_Device.h"

//--------------------------------------------------------------------+
// MACRO TYPEDEF CONSTANT ENUM DECLARATION
//--------------------------------------------------------------------+

//--------------------------------------------------------------------+
// Forward USB interrupt events to TinyUSB IRQ Handler
//--------------------------------------------------------------------+
extern "C" {

#if defined(CH32V4x7)
__attribute__((interrupt)) void USBHS1_IRQHandler(void) { tud_int_handler(0); }
#endif

// The board supplies its bootloader's reset convention, if it has one.
void ch32TinyUSBEnterBootloader(void) __attribute__((weak));

#if defined(CH32V20x)
// TinyUF2's double-tap magic 0xf01669ef, cut to the 16-bit backup register.
#define TINYUF2_DOUBLE_TAP_MAGIC 0xF016
#endif

// USBD (fsdev)
#if CFG_TUD_WCH_USBIP_FSDEV
__attribute__((interrupt("WCH-Interrupt-fast"))) void
USB_LP_CAN1_RX0_IRQHandler(void) {
  tud_int_handler(0);
}

__attribute__((interrupt("WCH-Interrupt-fast"))) void
USB_HP_CAN1_TX_IRQHandler(void) {
  tud_int_handler(0);
}

__attribute__((interrupt("WCH-Interrupt-fast"))) void
USBWakeUp_IRQHandler(void) {
  tud_int_handler(0);
}
#endif

// USBFS
#if CFG_TUD_WCH_USBIP_USBFS

#if defined(CH32V10x) || defined(CH32V20x)

#if defined(CH32V10x)
#define USBHDWakeUp_IRQHandler USBWakeUp_IRQHandler
#endif

__attribute__((interrupt("WCH-Interrupt-fast"))) void USBHD_IRQHandler(void) {
  tud_int_handler(0);
}

__attribute__((interrupt("WCH-Interrupt-fast"))) void
USBHDWakeUp_IRQHandler(void) {
  tud_int_handler(0);
}
#endif

#ifdef CH32V30x
__attribute__((interrupt("WCH-Interrupt-fast"))) void OTG_FS_IRQHandler(void) {
  tud_int_handler(0);
}
#endif

#if defined(CH32X035)
__attribute__((interrupt("WCH-Interrupt-fast"))) void USBFS_IRQHandler(void) {
  tud_int_handler(0);
}

__attribute__((interrupt("WCH-Interrupt-fast"))) void
USBFSWakeUp_IRQHandler(void) {
  tud_int_handler(0);
}
#endif

#endif

// USBHS
#if CFG_TUD_WCH_USBIP_USBHS
__attribute__((interrupt("WCH-Interrupt-fast"))) void USBHS_IRQHandler(void) {
  tud_int_handler(0);
}
#endif

void tusb_ch32_no_breakpoint(void) {}

void yield(void) {
  tud_task();
  if (tud_cdc_connected()) {
    tud_cdc_write_flush();
  }
}
}

//--------------------------------------------------------------------+
// Porting API
//--------------------------------------------------------------------+

void TinyUSB_Port_InitDevice(uint8_t rhport) {
#if defined(CH32V4x7)
#if HSE_VALUE != 25000000
#error "CH32V4x7 USBHS currently requires a 25 MHz external crystal"
#endif
  // USBHSPLL feeds the UTMI PHY independently of the CPU clock. Its source and
  // reference are writable only while it is off (RM 3.4.12): keep a locked PLL
  // so a second init does not stop the PHY clock under a running controller.
  if ((RCC->CTLR & RCC_USBHSPLLRDY) == 0) {
    RCC_HBPeriphClockCmd(RCC_HBPeriph_USBHS1, DISABLE);
    RCC->CTLR &= ~RCC_USBHSPLLON;
    RCC_USBHSPLLCLKConfig(RCC_USBHSPLLCLKSource_HSE);
    RCC_USBHSPLLReferConfig(RCC_USBHSPLLCKREFCLK_25M);
    RCC->CTLR |= RCC_USBHSPLLON;
    for (uint32_t timeout = 1000000; timeout && !(RCC->CTLR & RCC_USBHSPLLRDY);
         timeout--) {
    }
    if ((RCC->CTLR & RCC_USBHSPLLRDY) == 0) {
      TU_LOG1("CH32V4x7: USBHSPLL failed to lock\r\n");
      return;
    }
  }
  // not the RCC_UTMIxON macros: they are swapped against RCC_CFGR2
  RCC_UTMI1cmd(ENABLE);
  RCC_HBPeriphClockCmd(RCC_HBPeriph_USBHS1, ENABLE);
#endif
#if defined(CH32X035)
#if F_CPU != 48000000
#error "CH32X035 USB requires the 48 MHz clock"
#endif
  // USBFS runs from the 48 MHz HSI with no USB clock divider. The PHY and its
  // pins are configured through AFIO->CTLR, which the SDK header leaves
  // unnamed.
  const uint32_t AFIO_CTLR_UDM_PUE_MASK = 0x03;
  const uint32_t AFIO_CTLR_UDP_PUE_MASK = 0x0C;
  const uint32_t AFIO_CTLR_UDP_PUE_10K = 0x08;
  const uint32_t AFIO_CTLR_UDP_PUE_1K5 = 0x0C;
  const uint32_t AFIO_CTLR_USB_PHY_V33 = 0x40;
  const uint32_t AFIO_CTLR_USB_IOEN = 0x80;

  RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO | RCC_APB2Periph_GPIOC, ENABLE);
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBFS, ENABLE);

  // PC16 = UDM (floating input), PC17 = UDP (input pull-up), as in WCH's
  // USBFS device examples.
  GPIO_InitTypeDef gpio = {0};
  gpio.GPIO_Pin = GPIO_Pin_16;
  gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
  GPIO_Init(GPIOC, &gpio);
  gpio.GPIO_Pin = GPIO_Pin_17;
  gpio.GPIO_Mode = GPIO_Mode_IPU;
  GPIO_Init(GPIOC, &gpio);

  // The PHY setting depends on VDD: at 3.3 V it needs USB_PHY_V33 and a 1.5k
  // UDP pull-up, at 5 V a 10k pull-up. Detect VDD with the PVD at 4.0 V, then
  // restore the previous PVD level.
  RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR, ENABLE);
  const uint32_t pwr_ctlr = PWR->CTLR;
  PWR_PVDLevelConfig(PWR_PVDLevel_4V0);
  delayMicroseconds(10);
  const bool vdd_5v = PWR_GetFlagStatus(PWR_FLAG_PVDO) == RESET;
  PWR->CTLR = pwr_ctlr;

  uint32_t AFIO_CTLR_MASK =
      AFIO_CTLR_UDM_PUE_MASK | AFIO_CTLR_UDP_PUE_MASK | AFIO_CTLR_USB_PHY_V33;
  uint32_t afio_ctlr = AFIO->CTLR & ~AFIO_CTLR_MASK;
  if (vdd_5v) {
    afio_ctlr |= AFIO_CTLR_UDP_PUE_10K;
  } else {
    afio_ctlr |= AFIO_CTLR_USB_PHY_V33 | AFIO_CTLR_UDP_PUE_1K5;
  }
  AFIO->CTLR = afio_ctlr | AFIO_CTLR_USB_IOEN;

#elif CFG_TUD_WCH_USBIP_FSDEV || CFG_TUD_WCH_USBIP_USBFS
  // Full speed OTG or FSDev

#if defined(CH32V10x)
  EXTEN->EXTEN_CTR |= EXTEN_USBHD_IO_EN;
  EXTEN->EXTEN_CTR &= ~EXTEN_USB_5V_SEL;

#define RCC_AHBPeriph_OTG_FS RCC_AHBPeriph_USBHD
#endif

  uint8_t usb_div;
  switch (SystemCoreClock) {
#if defined(CH32V20x) || defined(CH32V30x)
  case 48000000:
    usb_div = 0; // div1
    break;
  case 96000000:
    usb_div = 1; // div2
    break;
  case 144000000:
    usb_div = 2; // div3
    break;
#elif defined(CH32V10x)
  case 48000000:
    usb_div = RCC_USBCLKSource_PLLCLK_Div1;
    break;
  case 72000000:
    usb_div = RCC_USBCLKSource_PLLCLK_1Div5;
    break;
#endif
  default:
    return; // unsupported
  }

#if defined(CH32V30x)
  RCC_OTGFSCLKConfig(usb_div);
#else
  RCC_USBCLKConfig(usb_div);
#endif

#if CFG_TUD_WCH_USBIP_FSDEV
  RCC_APB1PeriphClockCmd(RCC_APB1Periph_USB, ENABLE);
#endif

#if CFG_TUD_WCH_USBIP_USBFS
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_OTG_FS, ENABLE);
#endif
#endif

#if CFG_TUD_WCH_USBIP_USBHS
  // High speed USB: currently require 144MHz HSE, update later
  RCC_USBCLK48MConfig(RCC_USBCLK48MCLKSource_USBPHY);
  RCC_USBHSPLLCLKConfig(RCC_HSBHSPLLCLKSource_HSE);
  RCC_USBHSConfig(RCC_USBPLL_Div2);
  RCC_USBHSPLLCKREFCLKConfig(RCC_USBHSPLLCKREFCLK_4M);
  RCC_USBHSPHYPLLALIVEcmd(ENABLE);
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBHS, ENABLE);
#endif

  const tusb_rhport_init_t rh_init = {
      .role = TUSB_ROLE_DEVICE,
      .speed = TUD_OPT_HIGH_SPEED ? TUSB_SPEED_HIGH : TUSB_SPEED_FULL,
  };
  tusb_init(rhport, &rh_init);
}

void TinyUSB_Port_EnterDFU(void) {
  if (ch32TinyUSBEnterBootloader) {
    ch32TinyUSBEnterBootloader();
    return;
  }
#if defined(CH32V20x)
  // No board hook: use TinyUF2's convention. Its CH32V20x port enters the
  // bootloader when backup register DATAR10 holds the 16-bit double-tap magic
  // at reset. Without TinyUF2 installed, this only restarts the sketch.
  RCC_APB1PeriphClockCmd(RCC_APB1Periph_BKP | RCC_APB1Periph_PWR, ENABLE);
  PWR_BackupAccessCmd(ENABLE);
  BKP->DATAR10 = TINYUF2_DOUBLE_TAP_MAGIC;
  NVIC_SystemReset();
#endif
  // Reset to Boot ROM
  // Serial1.println("Reset to Boot ROM");
  //__disable_irq();
  // tud_deinit(0);
  //
  // // define function pointer to BOOT ROM address
  // void (*bootloader_entry)(void) = (void (*)(void))0x1FFF8000;
  // bootloader_entry();
  // while(1) {}
}

uint8_t TinyUSB_Port_GetSerialNumber(uint8_t serial_id[16]) {
  volatile uint32_t *ch32_uuid = ((volatile uint32_t *)0x1FFFF7E8UL);
  uint32_t *serial_32 = (uint32_t *)serial_id;
  serial_32[0] = ch32_uuid[0];
  serial_32[1] = ch32_uuid[1];
  serial_32[2] = ch32_uuid[2];

  return 12;
}

#endif
