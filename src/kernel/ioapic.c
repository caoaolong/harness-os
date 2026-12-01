#include <kernel/acpi.h>
#include <kernel/io.h>
#include <kernel/ioapic.h>
#include <kernel/lapic.h>
#include <kernel/memory/pmm.h>
#include <kernel/memory/vmm.h>
#include <kernel/pic.h>
#include <kernel/serial.h>

#define IOAPIC_REGSEL 0x00
#define IOAPIC_WINDOW 0x10

#define IOAPIC_ID 0x00
#define IOAPIC_VER 0x01
#define IOAPIC_REDTBL_BASE 0x10

#define IOAPIC_REDTBL_MASK (1u << 16)
#define IOAPIC_REDTBL_LEVEL (1u << 15)
#define IOAPIC_REDTBL_ACTIVE_LOW (1u << 13)

#define ACPI_MAX_IOAPICS_TRACKED 4

typedef struct ioapic_dev {
    volatile uint32_t *base;
    uint32_t gsi_base;
    uint32_t max_redir;
    uint8_t id;
} ioapic_dev_t;

static ioapic_dev_t g_ioapics[ACPI_MAX_IOAPICS_TRACKED];
static uint32_t g_ioapic_count;
static int g_ioapic_ready;

static uint32_t ioapic_read(ioapic_dev_t *dev, uint32_t reg) {
    dev->base[IOAPIC_REGSEL / 4] = reg;
    return dev->base[IOAPIC_WINDOW / 4];
}

static void ioapic_write(ioapic_dev_t *dev, uint32_t reg, uint32_t value) {
    dev->base[IOAPIC_REGSEL / 4] = reg;
    dev->base[IOAPIC_WINDOW / 4] = value;
}

static void ioapic_write_rte(ioapic_dev_t *dev, uint32_t pin, uint32_t low, uint32_t high) {
    uint32_t reg = IOAPIC_REDTBL_BASE + pin * 2u;

    /* High dword first, then low. */
    ioapic_write(dev, reg + 1, high);
    ioapic_write(dev, reg, low);
}

static ioapic_dev_t *ioapic_for_gsi(uint32_t gsi, uint32_t *pin_out) {
    uint32_t i;

    for (i = 0; i < g_ioapic_count; i++) {
        ioapic_dev_t *dev = &g_ioapics[i];
        uint32_t pins = dev->max_redir + 1u;

        if (gsi >= dev->gsi_base && gsi < dev->gsi_base + pins) {
            *pin_out = gsi - dev->gsi_base;
            return dev;
        }
    }
    return 0;
}

static void isa_irq_to_gsi(uint8_t isa_irq, uint32_t *gsi_out, uint32_t *flags_out) {
    const madt_info_t *madt = acpi_madt();
    uint32_t i;
    uint32_t gsi = (uint32_t)isa_irq;
    uint32_t rte = 0;

    if (madt != 0) {
        for (i = 0; i < madt->override_count; i++) {
            const acpi_iso_t *iso = &madt->overrides[i];

            if (iso->bus != 0 || iso->irq != isa_irq) {
                continue;
            }
            gsi = iso->gsi;
            if ((iso->flags & 0x3u) == 0x3u) {
                rte |= IOAPIC_REDTBL_ACTIVE_LOW;
            }
            if ((iso->flags & 0xCu) == 0xCu) {
                rte |= IOAPIC_REDTBL_LEVEL;
            }
            break;
        }
    }

    *gsi_out = gsi;
    *flags_out = rte;
}

void ioapic_route_isa_irq(uint8_t isa_irq, uint8_t vector, uint32_t dest_lapic_id) {
    uint32_t gsi;
    uint32_t flags;
    uint32_t pin;
    ioapic_dev_t *dev;
    uint32_t low;
    uint32_t high;

    if (!g_ioapic_ready) {
        kfailure("IOAPIC not ready, cannot route IRQ%u\n", isa_irq);
        return;
    }

    isa_irq_to_gsi(isa_irq, &gsi, &flags);
    dev = ioapic_for_gsi(gsi, &pin);
    if (dev == 0) {
        kfailure("IOAPIC: no window covers GSI %u (ISA IRQ %u)\n", gsi, isa_irq);
        return;
    }

    low = (uint32_t)vector | flags;
    high = dest_lapic_id << 24;
    ioapic_write_rte(dev, pin, low, high);
    ksuccess("IOAPIC route ISA IRQ%u -> GSI %u pin %u vec %u dest %u\n", isa_irq, gsi,
             pin, vector, dest_lapic_id);
}

int ioapic_active(void) {
    return g_ioapic_ready;
}

void irq_eoi(uint8_t isa_irq) {
    /* Acknowledge at the LAPIC when the IRQ arrived through the APIC
       subsystem: the APIC timer (IRQ0) or any IOAPIC-routed line. This
       must not depend on g_ioapic_ready alone, because APs start their
       APIC timer before init_ioapic runs and would otherwise EOI at the
       8259, leaving the LAPIC ISR stuck and wedging their tick. */
    if (g_ioapic_ready || (isa_irq == 0 && apic_timer_ready())) {
        lapic_eoi();
        return;
    }
    pic_eoi(isa_irq);
}

void init_ioapic(void) {
    const madt_info_t *madt;
    uint32_t i;
    uint32_t pin;

    madt = acpi_madt();
    if (madt == 0 || madt->ioapic_count == 0) {
        kfailure("IOAPIC missing from MADT, staying on PIC\n");
        return;
    }

    g_ioapic_count = 0;
    for (i = 0; i < madt->ioapic_count && i < ACPI_MAX_IOAPICS_TRACKED; i++) {
        ioapic_dev_t *dev = &g_ioapics[g_ioapic_count];
        uint64_t phys = (uint64_t)madt->ioapics[i].addr & ~(uint64_t)(PAGE_SIZE - 1);
        uint32_t ver;

        if (map_page(phys, phys, PTE_PRESENT | PTE_WRITABLE | PTE_CACHE_DISABLE) != 0) {
            kfailure("IOAPIC MMIO map failed, staying on PIC\n");
            return;
        }
        dev->base = (volatile uint32_t *)(uintptr_t)phys;
        dev->gsi_base = madt->ioapics[i].gsi_base;
        dev->id = madt->ioapics[i].id;
        ver = ioapic_read(dev, IOAPIC_VER);
        dev->max_redir = (ver >> 16) & 0xFFu;

        for (pin = 0; pin <= dev->max_redir; pin++) {
            ioapic_write_rte(dev, pin, IOAPIC_REDTBL_MASK, 0);
        }
        g_ioapic_count++;

        ksuccess("IOAPIC id=%u addr=%p gsi_base=%u max_redir=%u\n", (unsigned int)dev->id,
                 (void *)(uintptr_t)madt->ioapics[i].addr, dev->gsi_base, dev->max_redir);
    }

    g_ioapic_ready = 1;
}
