#ifndef HARNESS_FONT_H
#define HARNESS_FONT_H

#include <stdint.h>

#define FONT_W 8
#define FONT_H 19

const uint8_t *fb_font_glyph(char c);

#endif /* HARNESS_FONT_H */
