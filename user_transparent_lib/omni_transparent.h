#ifndef OMNI_TRANSPARENT_H
#define OMNI_TRANSPARENT_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — Master Umbrella Header
 *
 * Include this single header in any C or C++ PC application to control all
 * hardware peripherals on an OmniPy STM32F429 Gen3 board (wifi_omnipy_v105C)
 * transparently over Wi-Fi Z-Protocol (UDP or TCP Port 15555) or USB-CDC:
 *
 *   #include "omni_transparent.h"
 *
 * Hardware Peripherals Exposed (matching STM32F429VIT6 hardware names):
 *   - Transport : Z-UDP, Z-TCP, plain UDP/TCP, USB-CDC serial, Mode, LED, Buzzer
 *   - GPIO      : Wiegand Port ONLY (J4/J3: PE10, PE9, PE8, PE7, PA3, PA2)
 *   - UART      : USART1 TTL UART (K3: PA9/PA10; USART3 reserved for ESP32 Wi-Fi)
 *   - RS485     : USART2 Half-Duplex RS485 + OSDP Master/Slave (J2: PD5/PD6)
 *   - Relay     : Relay K1 SPDT (J6: PD7)
 *   - SPI       : SPI3 (MOD1/J10/J11: PB3-5, PA15 CS) & SPI4 (U3: PE11-14)
 *   - I2C       : I2C1 (MOD1/J10/J11: PB6/PB7) & I2C2 (K4/J7: PB10/PB11)
 *   - ADC       : ADC1 (J5: PC0) & ADC2 (J5: PC1) + Internal Chip Temperature
 *   - DAC       : DAC1 (J5: PA4) & DAC2 (J5: PA5) — Discrete & TIM6 DDS Waveforms
 *   - Wiegand   : 26/34/35/37-bit Codec + J4/J3 Reader Signaling & Feedback
 *   - JTAG/SWD  : IEEE 1149.1 JTAG Master & ARM CoreSight SWD Master over J4/J3
 *                 + High-Speed JLayer v1 Remote JTAG Client (TCP :15554)
 * ============================================================================
 */

#define OMNI_TRANSPARENT_VERSION_MAJOR 1
#define OMNI_TRANSPARENT_VERSION_MINOR 0
#define OMNI_TRANSPARENT_VERSION_PATCH 0

/* 1. Z-Protocol Transport (UDP / TCP / USB-CDC) */
#include "lib/transport/zproto_defs.h"
#include "lib/transport/ztransport.h"

/* 2. GPIO (Wiegand Port J4/J3 Only) */
#include "lib/gpio/wiegand_gpio.h"

/* 3. TTL UART (STM32 USART1 on K3 — USART3 reserved for ESP32 Wi-Fi) */
#include "lib/uart/usart1/usart1.h"

/* 4. RS485 Half-Duplex & OSDP (STM32 USART2 on J2) */
#include "lib/rs485/usart2/rs485_usart2.h"

/* 5. Relay K1 (PD7 on J6) */
#include "lib/relay/relay_k1.h"

/* 6. SPI Buses (STM32 SPI3 on MOD1/J10/J11 & SPI4 on U3) */
#include "lib/spi/spi_common.h"
#include "lib/spi/spi3/spi3.h"
#include "lib/spi/spi4/spi4.h"

/* 7. I2C Buses (STM32 I2C1 on MOD1/J10/J11 & I2C2 on K4/J7) */
#include "lib/i2c/i2c_common.h"
#include "lib/i2c/i2c1/i2c1.h"
#include "lib/i2c/i2c2/i2c2.h"

/* 8. ADC Channels (STM32 ADC1 PC0 & ADC2 PC1 on J5 + Internal Temp) */
#include "lib/adc/adc_common.h"
#include "lib/adc/adc1/adc1.h"
#include "lib/adc/adc2/adc2.h"

/* 9. DAC Channels (STM32 DAC1 PA4 & DAC2 PA5 on J5 — Discrete & Waveforms) */
#include "lib/dac/dac_common.h"
#include "lib/dac/dac1/dac1.h"
#include "lib/dac/dac2/dac2.h"

/* 10. Wiegand Access Control Protocol & Port (J4/J3) */
#include "lib/wiegand/wiegand.h"

/* 11. JTAG / SWD External Target Programmer, SPI Flash Vault & JLayer v1 */
#include "lib/jtag/jtag.h"
#include "lib/jtag/swd.h"
#include "lib/jtag/jlayer.h"
#include "lib/jtag/jtag_prog.h"
#include "lib/jtag/sjtag.h"

#endif /* OMNI_TRANSPARENT_H */
