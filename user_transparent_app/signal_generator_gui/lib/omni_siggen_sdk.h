#ifndef OMNI_SIGGEN_SDK_H
#define OMNI_SIGGEN_SDK_H

/*
 * ============================================================================
 * OmniPy Signal Generator & Oscilloscope — Self-Contained C11 SDK Umbrella
 *
 * Includes Z-Protocol transport (Z-UDP / Z-TCP / USB-CDC), 12-bit DAC static
 * + TIM6 50 kHz DDS waveform engine, and 12-bit ADC voltmeter / 200 kHz burst
 * capture with zero external repository dependencies.
 *
 * OmniPy STM32F429 Gen3 (wifi_omnipy_v105C) 2x4 J5 Analog Connector Mapping:
 *   - J5 DAC0 (Pin 2,   PA5 / STM32 DAC2)  <->  J5 ADC0 (Pins 5-6, PC0 / STM32 ADC1)
 *   - J5 DAC1 (Pin 4,7, PA4 / STM32 DAC1)  <->  J5 ADC1 (Pin 8,    PC1 / STM32 ADC2)
 * ============================================================================
 */

#include "transport/zproto_defs.h"
#include "transport/ztransport.h"
#include "dac/dac_common.h"
#include "adc/adc_common.h"

#endif /* OMNI_SIGGEN_SDK_H */
