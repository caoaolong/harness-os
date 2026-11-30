#ifndef HARNESS_BOOTINFO_H
#define HARNESS_BOOTINFO_H

// HarnessBoot -> kernel ABI. Keep synchronized with
// edk2/HarneessPkg/Include/HarnessBootInfo.h.
#include <stdint.h>

#define HARNESS_BOOT_INFO_ADDR  0x40000ULL
#define HARNESS_BOOT_INFO_MAGIC 0x4841524E455353ULL // "HARNESS"

typedef struct {
  uint64_t magic;
  uint64_t framebuffer_base;
  uint32_t framebuffer_width;
  uint32_t framebuffer_height;
  uint32_t framebuffer_pixels_per_scanline;
  uint32_t framebuffer_pixel_format;

  uint64_t memory_map;
  uint64_t memory_map_size;
  uint64_t descriptor_size;
  uint32_t descriptor_version;

  uint64_t rsdp;

  // AI-native：推理引擎常驻区（权重/KV-Cache mlock，不换出）
  uint64_t inference_reserved_base;
  uint64_t inference_reserved_size;

  uint32_t boot_flags;

  // Raw harness.cfg text kept by the loader (EfiLoaderData pages, 0 if absent).
  // Parsed by parse_boot_config() before PMM init reclaims those pages.
  uint64_t config_addr;
  uint64_t config_size;
} harness_boot_info_t;

typedef void (*harness_kernel_entry_t)(harness_boot_info_t *);

#endif /* HARNESS_BOOTINFO_H */
