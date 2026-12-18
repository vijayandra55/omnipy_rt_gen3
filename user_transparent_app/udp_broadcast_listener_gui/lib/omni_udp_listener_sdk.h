#ifndef OMNI_UDP_LISTENER_SDK_H
#define OMNI_UDP_LISTENER_SDK_H

/*
 * ============================================================================
 * OmniPy UDP Broadcast Listener & Board Identify — Self-Contained C11 SDK
 *
 * Include this single header in any C11 / C++17 project to listen for UDP
 * broadcast packets (default port 15556), decode OmniPy Z-Protocol / JSON /
 * Text / Binary beacons, send test broadcast packets, and control on-board
 * LEDs (L2..L7 on PD15..PD10) and Relay K1 (PD7 / J6) over Z-UDP / Z-TCP.
 * ============================================================================
 */

#include "transport/zproto_defs.h"
#include "transport/ztransport.h"
#include "relay/relay_k1.h"
#include "udp_broadcast.h"

#endif /* OMNI_UDP_LISTENER_SDK_H */
