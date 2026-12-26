#pragma once
#include <stdint.h>

// ================= display: 1.44" SPI TFT, 128x128, ST7735 =================
// Hardware SPI: SCK/SCL = GPIO18, SDA/MOSI = GPIO23 (fixed by the ESP32 SPI peripheral)
#define TFT_CS         5           // CS
#define TFT_DC        16           // DC (the module may call it A0 or RS)
#define TFT_RST        4           // RESET
#define TFT_ROTATION   0           // 0..3
// LED / BL (backlight) -> 3V3.  MISO / SDO (if present) -> leave unconnected.
// Panel variant: 1.44" 128x128 modules are normally the "green tab" type. If the picture is shifted a few pixels,
// has a noisy line on one edge, or has swapped colours, try INITR_BLACKTAB instead.
#define TFT_INIT_TAB   INITR_144GREENTAB

// ================= time (ESP32 internal clock + NTP, no RTC chip) =================
constexpr int32_t  TZ_OFFSET_SEC          = 19800;                // IST (UTC+5:30)
constexpr uint32_t NTP_INTERVAL_MS        = 60UL * 60 * 1000;     // next sync after a good one
constexpr uint32_t NTP_RETRY_MS           = 30UL * 60 * 1000;     // retry after Wi-Fi/NTP failure (clock already trusted)
constexpr uint32_t NTP_RETRY_UNSET_MS     = 30UL * 1000;          // retry fast while the clock is untrusted
constexpr uint32_t NTP_ATTEMPT_TIMEOUT_MS = 10000;                // give up on one NTP attempt after this

#define TIME_DEBUG 1                                              // 1 = print sync events on Serial
