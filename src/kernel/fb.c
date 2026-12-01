#include <kernel/fb.h>
#include <kernel/font.h>

/* EFI_GRAPHICS_PIXEL_FORMAT values we understand. */
#define PIXEL_FORMAT_RGBX 0
#define PIXEL_FORMAT_BGRX 1

static uint32_t *s_fb;
static uint32_t s_stride;
static uint32_t s_width;
static uint32_t s_height;
static uint32_t s_format;
static uint32_t s_fg;
static uint32_t s_bg;
static uint32_t s_cols;
static uint32_t s_rows;
static uint32_t s_cx;
static uint32_t s_cy;
static int s_ready;

static uint32_t pack_pixel(uint32_t rgb) {
    uint32_t r = (rgb >> 16) & 0xFF;
    uint32_t g = (rgb >> 8) & 0xFF;
    uint32_t b = rgb & 0xFF;

    if (s_format == PIXEL_FORMAT_BGRX) {
        return b | (g << 8) | (r << 16);
    }
    return r | (g << 8) | (b << 16);
}

static void fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t pixel) {
    uint32_t row, col;

    if (x >= s_width || y >= s_height) {
        return;
    }
    if (x + w > s_width) {
        w = s_width - x;
    }
    if (y + h > s_height) {
        h = s_height - y;
    }
    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            s_fb[(y + row) * s_stride + x + col] = pixel;
        }
    }
}

static void scroll_up(void) {
    uint32_t row;

    if (s_rows == 0) {
        return;
    }
    for (row = 0; row + 1 < s_rows; row++) {
        uint32_t src = (row + 1) * FONT_H;
        uint32_t dst = row * FONT_H;
        uint32_t n = s_width * FONT_H;
        uint32_t i;

        /* Overlap-safe: destination is above the source. */
        for (i = 0; i < n; i++) {
            s_fb[dst * s_stride + i] = s_fb[src * s_stride + i];
        }
    }
    fill_rect(0, (s_rows - 1) * FONT_H, s_width, FONT_H, s_bg);
}

static void newline(void) {
    s_cx = 0;
    s_cy++;
    while (s_cy >= s_rows) {
        scroll_up();
        s_cy = s_rows - 1;
    }
}

static void draw_glyph(uint32_t px, uint32_t py, const uint8_t *glyph) {
    uint32_t row, col;

    for (row = 0; row < FONT_H; row++) {
        uint8_t bits = glyph[row];

        for (col = 0; col < FONT_W; col++) {
            s_fb[(py + row) * s_stride + px + col] =
                (bits & (0x80u >> col)) ? s_fg : s_bg;
        }
    }
}

void fb_init(const harness_boot_info_t *boot) {
    if (boot == 0 || boot->framebuffer_base == 0 || boot->framebuffer_width == 0 ||
        boot->framebuffer_height == 0 || boot->framebuffer_pixels_per_scanline == 0) {
        return;
    }
    if (boot->framebuffer_pixel_format != PIXEL_FORMAT_RGBX &&
        boot->framebuffer_pixel_format != PIXEL_FORMAT_BGRX) {
        return;
    }

    s_fb = (uint32_t *)(uintptr_t)boot->framebuffer_base;
    s_stride = boot->framebuffer_pixels_per_scanline;
    s_width = boot->framebuffer_width;
    s_height = boot->framebuffer_height;
    s_format = boot->framebuffer_pixel_format;
    s_fg = pack_pixel(FB_WHITE);
    s_bg = pack_pixel(FB_BLACK);
    s_cols = s_width / FONT_W;
    s_rows = s_height / FONT_H;
    s_cx = 0;
    s_cy = 0;
    if (s_cols == 0 || s_rows == 0) {
        s_fb = 0;
        return;
    }

    /* Kernel owns the display from here; wipe firmware text. */
    fill_rect(0, 0, s_width, s_height, s_bg);
    s_ready = 1;
}

int fb_available(void) {
    return s_ready;
}

void fb_set_color(uint32_t rgb) {
    if (!s_ready) {
        return;
    }
    s_fg = pack_pixel(rgb);
}

void fb_putc(char c) {
    uint8_t u = (uint8_t)c;
    uint32_t px, py;

    if (!s_ready) {
        return;
    }
    if (u == '\n') {
        newline();
        return;
    }
    if (u == '\r') {
        s_cx = 0;
        return;
    }
    if (u == '\b') {
        /* Destructive backspace: erase the cell under the cursor. */
        if (s_cx > 0) {
            s_cx--;
            draw_glyph(s_cx * FONT_W, s_cy * FONT_H, fb_font_glyph(' '));
        }
        return;
    }

    px = s_cx * FONT_W;
    py = s_cy * FONT_H;
    if (px + FONT_W <= s_width && py + FONT_H <= s_height) {
        draw_glyph(px, py, fb_font_glyph(c));
    }
    s_cx++;
    if (s_cx >= s_cols) {
        newline();
    }
}

void fb_write(const char *text) {
    if (text == 0) {
        return;
    }
    while (*text != '\0') {
        fb_putc(*text++);
    }
}

void fb_clear(void) {
    if (!s_ready) {
        return;
    }
    fill_rect(0, 0, s_width, s_height, s_bg);
    s_cx = 0;
    s_cy = 0;
}
