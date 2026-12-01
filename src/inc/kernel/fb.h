#ifndef HARNESS_FB_H
#define HARNESS_FB_H

#include <stdint.h>

#include <kernel/bootinfo.h>

/* 32-bit RGB text colors (0xRRGGBB), converted to the GOP pixel
 * format on output. */
#define FB_WHITE 0xE8E8E8U
#define FB_GREEN 0x00FF00U
#define FB_RED 0xFF0000U
#define FB_BLACK 0x000000U

/* Minimal single-CPU text console on the UEFI GOP framebuffer.
 * All functions are safe to call before init (they no-op); use this
 * when GOP is absent so serial-only machines keep working. */
void fb_init(const harness_boot_info_t *boot);
int fb_available(void);
void fb_set_color(uint32_t rgb);
void fb_putc(char c);
void fb_write(const char *text);

/* Wipe the whole framebuffer and home the cursor. */
void fb_clear(void);

#endif /* HARNESS_FB_H */
