#ifndef HARNESS_ACPI_H
#define HARNESS_ACPI_H

#include <stdint.h>

#include <kernel/bootinfo.h>

#define ACPI_MAX_CPUS 16
#define ACPI_MAX_IOAPICS 4
#define ACPI_MAX_OVERRIDES 32

typedef struct acpi_sdt_header {
    char signature[4];
    uint32_t length;
    uint8_t revision;
    uint8_t checksum;
    char oem_id[6];
    char oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} __attribute__((packed)) acpi_sdt_header_t;

typedef struct acpi_rsdp {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_address;
    uint32_t length;
    uint64_t xsdt_address;
    uint8_t ext_checksum;
    uint8_t reserved[3];
} __attribute__((packed)) acpi_rsdp_t;

typedef struct acpi_cpu {
    uint8_t acpi_processor_id;
    uint8_t apic_id;
    uint32_t flags;
} acpi_cpu_t;

typedef struct acpi_ioapic {
    uint8_t id;
    uint32_t addr;
    uint32_t gsi_base;
} acpi_ioapic_t;

typedef struct acpi_iso {
    uint8_t bus;
    uint8_t irq;
    uint32_t gsi;
    uint16_t flags;
} acpi_iso_t;

typedef struct madt_info {
    uint64_t lapic_addr;
    uint32_t flags;

    uint32_t cpu_count;
    acpi_cpu_t cpus[ACPI_MAX_CPUS];

    uint32_t ioapic_count;
    acpi_ioapic_t ioapics[ACPI_MAX_IOAPICS];

    uint32_t override_count;
    acpi_iso_t overrides[ACPI_MAX_OVERRIDES];
} madt_info_t;

/* Walk RSDP -> XSDT/RSDT -> MADT; NULL when unavailable (UP boot). */
void init_acpi(const harness_boot_info_t *boot);
const madt_info_t *acpi_madt(void);

#endif /* HARNESS_ACPI_H */
