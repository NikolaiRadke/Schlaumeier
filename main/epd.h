#pragma once
#include <stdint.h>
#include <stdbool.h>

// Framebuffer: 200x200, 1 Bit pro Pixel, 1 = weiss, 0 = schwarz
#define EPD_BUF_SIZE (200 * 200 / 8)

void epd_init(void);
// Schickt den Puffer ans Display. full=true: voller Refresh (gegen Ghosting),
// sonst Partial Refresh (schnell, ohne Flackern).
void epd_show(const uint8_t *buf, bool full);
void epd_sleep(void);
