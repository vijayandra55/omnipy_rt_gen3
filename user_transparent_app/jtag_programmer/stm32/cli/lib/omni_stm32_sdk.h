#ifndef OMNI_STM32_SDK_H
#define OMNI_STM32_SDK_H

/*
 * ============================================================================
 * OmniPy STM32 Programmer — Self-Contained Open-Source C11 SDK Umbrella Header
 *
 * Includes only the minimal transport, Wiegand GPIO, and JTAG/SWD/JLayer
 * protocol modules required to program connected STM32 microcontrollers via
 * an OmniPy board (USB-CDC, Z-UDP, Z-TCP) or JLayer v1 remote JTAG server.
 *
 * Zero external library dependencies beyond standard C11 & OS sockets/serial.
 * ============================================================================
 */

#include "transport/zproto_defs.h"
#include "transport/ztransport.h"
#include "gpio/wiegand_gpio.h"
#include "jtag/swd.h"
#include "jtag/jlayer.h"
#include "jtag/jtag_prog.h"
#include "jtag/sjtag.h"

#endif /* OMNI_STM32_SDK_H */
