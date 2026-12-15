#ifndef LQFP100_PINOUT_HPP
#define LQFP100_PINOUT_HPP

#ifdef __cplusplus
#include <cstdint>
#include <string>
#include <vector>
#else
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#ifndef nullptr
#define nullptr NULL
#endif
#endif

typedef enum {
    PIN_TYPE_GPIO = 0,
    PIN_TYPE_POWER,
    PIN_TYPE_GND,
    PIN_TYPE_RESET,
    PIN_TYPE_BOOT,
    PIN_TYPE_VCAP,
    PIN_TYPE_VREF
} PinType;

typedef enum {
    PIN_LEVEL_LOW = 0,
    PIN_LEVEL_HIGH = 1,
    PIN_LEVEL_FLOATING = 2
} PinLogicLevel;

typedef struct Lqfp100PinInfo {
    int pin_num;          // 1 to 100
    const char *name;     // "PE2", "PC13", "VDD", "VSS", etc.
    char port;            // 'A'..'I' for GPIO, or '-' for non-GPIO
    int bit;              // 0..15 for GPIO, or -1 for non-GPIO
    PinType type;
    const char *desc;     // Alternate function / role
    int side;             // 0=West (1..25), 1=South (26..50), 2=East (51..75), 3=North (76..100)
} Lqfp100PinInfo;

// Canonical 100-pin LQFP definition for STM32F429 / STM32F407
static const Lqfp100PinInfo g_lqfp100_pins[100] = {
    // --- Side 0: West (Pins 1..25, Top to Bottom) ---
    {  1, "PE2",   'E',  2, PIN_TYPE_GPIO,  "TRACECLK / SPI4_SCK / FMC_A23", 0 },
    {  2, "PE3",   'E',  3, PIN_TYPE_GPIO,  "TRACED0 / SAI1_SDB / FMC_A19", 0 },
    {  3, "PE4",   'E',  4, PIN_TYPE_GPIO,  "TRACED1 / SPI4_NSS / FMC_A20", 0 },
    {  4, "PE5",   'E',  5, PIN_TYPE_GPIO,  "TRACED2 / TIM9_CH1 / FMC_A21", 0 },
    {  5, "PE6",   'E',  6, PIN_TYPE_GPIO,  "TRACED3 / TIM9_CH2 / FMC_A22", 0 },
    {  6, "VBAT",  '-', -1, PIN_TYPE_POWER, "Backup Battery Supply (1.65V-3.6V)", 0 },
    {  7, "PC13",  'C', 13, PIN_TYPE_GPIO,  "RTC_AF1 / TAMP1 / WKUP2", 0 },
    {  8, "PC14",  'C', 14, PIN_TYPE_GPIO,  "OSC32_IN / RCC_OSC32_IN", 0 },
    {  9, "PC15",  'C', 15, PIN_TYPE_GPIO,  "OSC32_OUT / RCC_OSC32_OUT", 0 },
    { 10, "VSS",   '-', -1, PIN_TYPE_GND,   "Ground (VSS)", 0 },
    { 11, "VDD",   '-', -1, PIN_TYPE_POWER, "Digital Power (+3.3V)", 0 },
    { 12, "PH0",   'H',  0, PIN_TYPE_GPIO,  "OSC_IN / High-Speed Crystal In", 0 },
    { 13, "PH1",   'H',  1, PIN_TYPE_GPIO,  "OSC_OUT / High-Speed Crystal Out", 0 },
    { 14, "NRST",  '-', -1, PIN_TYPE_RESET, "Main System Reset (Active Low)", 0 },
    { 15, "PC0",   'C',  0, PIN_TYPE_GPIO,  "ADC123_IN10 / FMC_SDNWE", 0 },
    { 16, "PC1",   'C',  1, PIN_TYPE_GPIO,  "ADC123_IN11 / ETH_MDC", 0 },
    { 17, "PC2",   'C',  2, PIN_TYPE_GPIO,  "ADC123_IN12 / SPI2_MISO", 0 },
    { 18, "PC3",   'C',  3, PIN_TYPE_GPIO,  "ADC123_IN13 / SPI2_MOSI", 0 },
    { 19, "VDD",   '-', -1, PIN_TYPE_POWER, "Digital Power (+3.3V)", 0 },
    { 20, "VSSA",  '-', -1, PIN_TYPE_GND,   "Analog Ground", 0 },
    { 21, "VREF+", '-', -1, PIN_TYPE_VREF,  "Analog Reference Voltage", 0 },
    { 22, "VDDA",  '-', -1, PIN_TYPE_POWER, "Analog Power (+3.3V)", 0 },
    { 23, "PA0",   'A',  0, PIN_TYPE_GPIO,  "WKUP / USART2_CTS / ADC123_IN0", 0 },
    { 24, "PA1",   'A',  1, PIN_TYPE_GPIO,  "USART2_RTS / ETH_REF_CLK / ADC123_IN1", 0 },
    { 25, "PA2",   'A',  2, PIN_TYPE_GPIO,  "USART2_TX / TIM2_CH3 / ADC123_IN2", 0 },

    // --- Side 1: South (Pins 26..50, Left to Right) ---
    { 26, "PA3",   'A',  3, PIN_TYPE_GPIO,  "USART2_RX / TIM2_CH4 / ADC123_IN3", 1 },
    { 27, "VSS",   '-', -1, PIN_TYPE_GND,   "Ground (VSS)", 1 },
    { 28, "VDD",   '-', -1, PIN_TYPE_POWER, "Digital Power (+3.3V)", 1 },
    { 29, "PA4",   'A',  4, PIN_TYPE_GPIO,  "DAC_OUT1 / SPI1_NSS / ADC12_IN4", 1 },
    { 30, "PA5",   'A',  5, PIN_TYPE_GPIO,  "DAC_OUT2 / SPI1_SCK / ADC12_IN5", 1 },
    { 31, "PA6",   'A',  6, PIN_TYPE_GPIO,  "SPI1_MISO / TIM3_CH1 / Buzzer", 1 },
    { 32, "PA7",   'A',  7, PIN_TYPE_GPIO,  "SPI1_MOSI / TIM3_CH2 / ADC12_IN7", 1 },
    { 33, "PC4",   'C',  4, PIN_TYPE_GPIO,  "ETH_RXD0 / ADC12_IN14", 1 },
    { 34, "PC5",   'C',  5, PIN_TYPE_GPIO,  "ETH_RXD1 / ADC12_IN15", 1 },
    { 35, "PB0",   'B',  0, PIN_TYPE_GPIO,  "TIM3_CH3 / ETH_RXD2 / ADC12_IN8", 1 },
    { 36, "PB1",   'B',  1, PIN_TYPE_GPIO,  "TIM3_CH4 / ETH_RXD3 / ADC12_IN9", 1 },
    { 37, "PB2",   'B',  2, PIN_TYPE_GPIO,  "BOOT1 / QSPI_CLK", 1 },
    { 38, "PE7",   'E',  7, PIN_TYPE_GPIO,  "TIM1_ETR / FMC_D4", 1 },
    { 39, "PE8",   'E',  8, PIN_TYPE_GPIO,  "TIM1_CH1N / FMC_D5", 1 },
    { 40, "PE9",   'E',  9, PIN_TYPE_GPIO,  "TIM1_CH1 / FMC_D6", 1 },
    { 41, "PE10",  'E', 10, PIN_TYPE_GPIO,  "TIM1_CH2N / FMC_D7", 1 },
    { 42, "PE11",  'E', 11, PIN_TYPE_GPIO,  "TIM1_CH2 / FMC_D8", 1 },
    { 43, "PE12",  'E', 12, PIN_TYPE_GPIO,  "TIM1_CH3N / FMC_D9", 1 },
    { 44, "PE13",  'E', 13, PIN_TYPE_GPIO,  "TIM1_CH3 / FMC_D10", 1 },
    { 45, "PE14",  'E', 14, PIN_TYPE_GPIO,  "TIM1_CH4 / FMC_D11", 1 },
    { 46, "PE15",  'E', 15, PIN_TYPE_GPIO,  "TIM1_BKIN / FMC_D12", 1 },
    { 47, "PB10",  'B', 10, PIN_TYPE_GPIO,  "I2C2_SCL / USART3_TX", 1 },
    { 48, "PB11",  'B', 11, PIN_TYPE_GPIO,  "I2C2_SDA / USART3_RX", 1 },
    { 49, "VCAP1", '-', -1, PIN_TYPE_VCAP,  "Core Voltage Filter Capacitor 1", 1 },
    { 50, "VDD",   '-', -1, PIN_TYPE_POWER, "Digital Power (+3.3V)", 1 },

    // --- Side 2: East (Pins 51..75, Bottom to Top) ---
    { 51, "PB12",  'B', 12, PIN_TYPE_GPIO,  "SPI2_NSS / I2S2_WS / CAN2_RX", 2 },
    { 52, "PB13",  'B', 13, PIN_TYPE_GPIO,  "SPI2_SCK / I2S2_CK / CAN2_TX", 2 },
    { 53, "PB14",  'B', 14, PIN_TYPE_GPIO,  "SPI2_MISO / TIM12_CH1 / USART3_RTS", 2 },
    { 54, "PB15",  'B', 15, PIN_TYPE_GPIO,  "SPI2_MOSI / TIM12_CH2 / USART3_CTS", 2 },
    { 55, "PD8",   'D',  8, PIN_TYPE_GPIO,  "USART3_TX / FMC_D13", 2 },
    { 56, "PD9",   'D',  9, PIN_TYPE_GPIO,  "USART3_RX / FMC_D14", 2 },
    { 57, "PD10",  'D', 10, PIN_TYPE_GPIO,  "USART3_CK / FMC_D15", 2 },
    { 58, "PD11",  'D', 11, PIN_TYPE_GPIO,  "USART3_CTS / FMC_A16", 2 },
    { 59, "PD12",  'D', 12, PIN_TYPE_GPIO,  "TIM4_CH1 / FMC_A17", 2 },
    { 60, "PD13",  'D', 13, PIN_TYPE_GPIO,  "TIM4_CH2 / FMC_A18", 2 },
    { 61, "PD14",  'D', 14, PIN_TYPE_GPIO,  "TIM4_CH3 / FMC_D0", 2 },
    { 62, "PD15",  'D', 15, PIN_TYPE_GPIO,  "TIM4_CH4 / FMC_D1", 2 },
    { 63, "PC6",   'C',  6, PIN_TYPE_GPIO,  "USART6_TX / TIM8_CH1 / SDIO_D6", 2 },
    { 64, "PC7",   'C',  7, PIN_TYPE_GPIO,  "USART6_RX / TIM8_CH2 / SDIO_D7", 2 },
    { 65, "PC8",   'C',  8, PIN_TYPE_GPIO,  "TIM8_CH3 / SDIO_D0", 2 },
    { 66, "PC9",   'C',  9, PIN_TYPE_GPIO,  "TIM8_CH4 / SDIO_D1", 2 },
    { 67, "PA8",   'A',  8, PIN_TYPE_GPIO,  "RCC_MCO_1 / TIM1_CH1 (User SW1)", 2 },
    { 68, "PA9",   'A',  9, PIN_TYPE_GPIO,  "USART1_TX / TIM1_CH2", 2 },
    { 69, "PA10",  'A', 10, PIN_TYPE_GPIO,  "USART1_RX / TIM1_CH3", 2 },
    { 70, "PA11",  'A', 11, PIN_TYPE_GPIO,  "USART1_CTS / CAN1_RX / USB_FS_DM", 2 },
    { 71, "PA12",  'A', 12, PIN_TYPE_GPIO,  "USART1_RTS / CAN1_TX / USB_FS_DP", 2 },
    { 72, "PA13",  'A', 13, PIN_TYPE_GPIO,  "JTMS-SWDIO / Debug Data", 2 },
    { 73, "VCAP2", '-', -1, PIN_TYPE_VCAP,  "Core Voltage Filter Capacitor 2", 2 },
    { 74, "VSS",   '-', -1, PIN_TYPE_GND,   "Ground (VSS)", 2 },
    { 75, "VDD",   '-', -1, PIN_TYPE_POWER, "Digital Power (+3.3V)", 2 },

    // --- Side 3: North (Pins 76..100, Right to Left) ---
    { 76, "PA14",  'A', 14, PIN_TYPE_GPIO,  "JTCK-SWCLK / Debug Clock", 3 },
    { 77, "PA15",  'A', 15, PIN_TYPE_GPIO,  "JTDI / SPI3_NSS / TIM2_CH1", 3 },
    { 78, "PC10",  'C', 10, PIN_TYPE_GPIO,  "UART4_TX / SPI3_SCK / SDIO_D2", 3 },
    { 79, "PC11",  'C', 11, PIN_TYPE_GPIO,  "UART4_RX / SPI3_MISO / SDIO_D3", 3 },
    { 80, "PC12",  'C', 12, PIN_TYPE_GPIO,  "UART5_TX / SPI3_MOSI / SDIO_CK", 3 },
    { 81, "PD0",   'D',  0, PIN_TYPE_GPIO,  "CAN1_RX / FMC_D2 (LED1)", 3 },
    { 82, "PD1",   'D',  1, PIN_TYPE_GPIO,  "CAN1_TX / FMC_D3 (LED2)", 3 },
    { 83, "PD2",   'D',  2, PIN_TYPE_GPIO,  "TIM3_ETR / UART5_RX (LED3)", 3 },
    { 84, "PD3",   'D',  3, PIN_TYPE_GPIO,  "USART2_CTS / FMC_CLK (LED4)", 3 },
    { 85, "PD4",   'D',  4, PIN_TYPE_GPIO,  "USART2_RTS / FMC_NOE (LED5)", 3 },
    { 86, "PD5",   'D',  5, PIN_TYPE_GPIO,  "USART2_TX / FMC_NWE (LED6)", 3 },
    { 87, "PD6",   'D',  6, PIN_TYPE_GPIO,  "USART2_RX / FMC_NWAIT", 3 },
    { 88, "PD7",   'D',  7, PIN_TYPE_GPIO,  "USART2_CK / FMC_NE1 (Relay)", 3 },
    { 89, "PB3",   'B',  3, PIN_TYPE_GPIO,  "JTDO-TRACESWO / SPI3_SCK", 3 },
    { 90, "PB4",   'B',  4, PIN_TYPE_GPIO,  "NJTRST / SPI3_MISO", 3 },
    { 91, "PB5",   'B',  5, PIN_TYPE_GPIO,  "I2C1_SMBA / CAN2_RX / SPI3_MOSI", 3 },
    { 92, "PB6",   'B',  6, PIN_TYPE_GPIO,  "I2C1_SCL / TIM4_CH1 / CAN2_TX", 3 },
    { 93, "PB7",   'B',  7, PIN_TYPE_GPIO,  "I2C1_SDA / TIM4_CH2 / USART1_RX", 3 },
    { 94, "BOOT0", '-', -1, PIN_TYPE_BOOT,  "Boot Mode Select (0=Flash, 1=SysMem)", 3 },
    { 95, "PB8",   'B',  8, PIN_TYPE_GPIO,  "I2C1_SCL / CAN1_RX / TIM4_CH3", 3 },
    { 96, "PB9",   'B',  9, PIN_TYPE_GPIO,  "I2C1_SDA / CAN1_TX / TIM4_CH4", 3 },
    { 97, "PE0",   'E',  0, PIN_TYPE_GPIO,  "TIM4_ETR / FMC_NBL0", 3 },
    { 98, "PE1",   'E',  1, PIN_TYPE_GPIO,  "FMC_NBL1", 3 },
    { 99, "VSS",   '-', -1, PIN_TYPE_GND,   "Ground (VSS)", 3 },
    { 100, "VDD",  '-', -1, PIN_TYPE_POWER, "Digital Power (+3.3V)", 3 }
};

// Helper: Find pin info by package pin number (1..100)
static inline const Lqfp100PinInfo* lqfp100_get_by_pin(int pin_num) {
    if (pin_num >= 1 && pin_num <= 100) {
        return &g_lqfp100_pins[pin_num - 1];
    }
#ifdef __cplusplus
    return nullptr;
#else
    return NULL;
#endif
}

// Helper: Find pin info by GPIO port and bit
static inline const Lqfp100PinInfo* lqfp100_get_by_gpio(char port, int bit) {
    if (port >= 'a' && port <= 'z') port = port - 'a' + 'A';
    for (int i = 0; i < 100; i++) {
        if (g_lqfp100_pins[i].port == port && g_lqfp100_pins[i].bit == bit) {
            return &g_lqfp100_pins[i];
        }
    }
#ifdef __cplusplus
    return nullptr;
#else
    return NULL;
#endif
}

#ifdef __cplusplus
static inline const Lqfp100PinInfo* lqfp100_get_by_name(const std::string &name) {
    for (int i = 0; i < 100; i++) {
        if (name == g_lqfp100_pins[i].name) {
            return &g_lqfp100_pins[i];
        }
    }
    return nullptr;
}
#endif

#endif // LQFP100_PINOUT_HPP
