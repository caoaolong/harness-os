#include <kernel/acpi.h>
#include <kernel/cpu.h>
#include <kernel/lapic.h>
#include <kernel/memory/pmm.h>
#include <kernel/memory/vmm.h>
#include <kernel/pit.h>
#include <kernel/serial.h>
#include <kernel/timer.h>

#define LAPIC_ID 0x020
#define LAPIC_VER 0x030
#define LAPIC_EOI 0x0B0
#define LAPIC_SVR 0x0F0
#define LAPIC_LVT_TIMER 0x320
#define LAPIC_INIT_COUNT 0x380
#define LAPIC_CUR_COUNT 0x390
#define LAPIC_DIVIDE 0x3E0
#define LAPIC_ICR_LOW 0x300
#define LAPIC_ICR_HIGH 0x310

#define IA32_APIC_BASE_MSR 0x1B
#define APIC_BASE_ENABLE (1ULL << 11)
#define APIC_BASE_X2APIC (1ULL << 10)
#define APIC_BASE_ADDR_MASK 0xFFFFF000ULL

#define LAPIC_SVR_ENABLE (1u << 8)
#define LAPIC_TIMER_PERIODIC (1u << 17)
#define LAPIC_LVT_MASKED (1u << 16)
#define LAPIC_DIVIDE_BY_16 0x3u

#define ICR_VECTOR_MASK 0xFFu
#define ICR_DELIVERY_INIT (5u << 8)
#define ICR_DELIVERY_SIPI (6u << 8)
#define ICR_DELIVERY_STATUS (1u << 12)
#define ICR_LEVEL_ASSERT (1u << 14)
#define ICR_TRIGGER_LEVEL (1u << 15)

static volatile uint32_t *g_lapic;
static uint32_t g_bsp_apic_id;
static int g_lapic_ready;

static void lapic_halt(const char *msg) {
    kfailure("FATAL: %s\n", msg);
    for (;;) {
        __asm__ volatile("cli\n\thlt");
    }
}

static uint32_t g_apic_timer_init_count;

static uint32_t lapic_read(uint32_t reg) {
    return g_lapic[reg / 4];
}

static void lapic_write(uint32_t reg, uint32_t value) {
    g_lapic[reg / 4] = value;
    (void)lapic_read(LAPIC_ID);
}

void lapic_eoi(void) {
    if (g_lapic != 0) {
        lapic_write(LAPIC_EOI, 0);
    }
}

uint32_t lapic_id(void) {
    if (g_lapic == 0) {
        lapic_halt("lapic_id before init_lapic");
    }
    return lapic_read(LAPIC_ID) >> 24;
}

static void lapic_wait_icr(void) {
    while (lapic_read(LAPIC_ICR_LOW) & ICR_DELIVERY_STATUS) {
        cpu_pause();
    }
}

static void lapic_icr_write(uint32_t dest_apic_id, uint32_t low) {
    lapic_wait_icr();
    lapic_write(LAPIC_ICR_HIGH, dest_apic_id << 24);
    lapic_write(LAPIC_ICR_LOW, low);
}

void lapic_start_ap(uint32_t apic_id, uint8_t vector_page) {
    uint32_t i;

    if (g_lapic == 0) {
        lapic_halt("lapic_start_ap before init_lapic");
    }

    lapic_icr_write(apic_id, ICR_DELIVERY_INIT | ICR_LEVEL_ASSERT | ICR_TRIGGER_LEVEL);
    for (i = 0; i < 1000000; i++) {
        cpu_pause();
    }

    lapic_icr_write(apic_id, ICR_DELIVERY_INIT | ICR_TRIGGER_LEVEL);
    for (i = 0; i < 1000000; i++) {
        cpu_pause();
    }

    lapic_icr_write(apic_id, ICR_DELIVERY_SIPI | (vector_page & ICR_VECTOR_MASK));
    for (i = 0; i < 20000; i++) {
        cpu_pause();
    }
    lapic_icr_write(apic_id, ICR_DELIVERY_SIPI | (vector_page & ICR_VECTOR_MASK));
}

void init_lapic(void) {
    const madt_info_t *madt;
    uint64_t phys;
    uint64_t msr;
    uint32_t id;
    uint32_t ver;

    if (!cpu_has_apic()) {
        kfailure("no local APIC (CPUID), staying UP\n");
        return;
    }

    madt = acpi_madt();
    if (madt == 0 || madt->lapic_addr == 0) {
        kfailure("LAPIC address unavailable, staying UP\n");
        return;
    }

    phys = madt->lapic_addr & ~(uint64_t)(PAGE_SIZE - 1);
    if (map_page(phys, phys, PTE_PRESENT | PTE_WRITABLE | PTE_CACHE_DISABLE) != 0) {
        lapic_halt("map LAPIC MMIO failed");
    }
    g_lapic = (volatile uint32_t *)(uintptr_t)phys;

    msr = read_msr(IA32_APIC_BASE_MSR);
    if (msr & APIC_BASE_X2APIC) {
        lapic_halt("x2APIC mode unsupported");
    }
    msr |= APIC_BASE_ENABLE;
    if ((msr & APIC_BASE_ADDR_MASK) == 0) {
        msr |= phys;
    }
    write_msr(IA32_APIC_BASE_MSR, msr);

    lapic_write(LAPIC_SVR, LAPIC_SVR_ENABLE | LAPIC_SPURIOUS_VECTOR);

    id = lapic_read(LAPIC_ID) >> 24;
    ver = lapic_read(LAPIC_VER) & 0xFFu;
    g_bsp_apic_id = id;
    g_lapic_ready = 1;
    ksuccess("LAPIC base=%p id=%u version=0x%x\n", (void *)(uintptr_t)phys, id, ver);
}

void lapic_ap_init(void) {
    uint64_t msr;

    if (g_lapic == 0) {
        lapic_halt("lapic_ap_init: LAPIC not mapped");
    }

    msr = read_msr(IA32_APIC_BASE_MSR);
    msr |= APIC_BASE_ENABLE;
    write_msr(IA32_APIC_BASE_MSR, msr);

    lapic_write(LAPIC_SVR, LAPIC_SVR_ENABLE | LAPIC_SPURIOUS_VECTOR);
}

int lapic_ready(void) {
    return g_lapic_ready;
}

uint32_t lapic_bsp_id(void) {
    return g_bsp_apic_id;
}

void lapic_timer_start(uint32_t init_count, uint8_t vector) {
    if (g_lapic == 0) {
        lapic_halt("lapic_timer_start before init_lapic");
    }

    lapic_write(LAPIC_LVT_TIMER, LAPIC_LVT_MASKED);
    lapic_write(LAPIC_INIT_COUNT, 0);

    lapic_write(LAPIC_DIVIDE, LAPIC_DIVIDE_BY_16);
    lapic_write(LAPIC_LVT_TIMER, LAPIC_TIMER_PERIODIC | vector);
    lapic_write(LAPIC_INIT_COUNT, init_count);
}

void lapic_timer_stop(void) {
    if (g_lapic == 0) {
        return;
    }

    lapic_write(LAPIC_LVT_TIMER, LAPIC_LVT_MASKED);
    lapic_write(LAPIC_INIT_COUNT, 0);
}

void lapic_timer_calib_start(void) {
    if (g_lapic == 0) {
        lapic_halt("lapic_timer_calib_start before init_lapic");
    }

    lapic_write(LAPIC_LVT_TIMER, LAPIC_LVT_MASKED);
    lapic_write(LAPIC_INIT_COUNT, 0);
    lapic_write(LAPIC_DIVIDE, LAPIC_DIVIDE_BY_16);
    lapic_write(LAPIC_LVT_TIMER, LAPIC_LVT_MASKED);
    lapic_write(LAPIC_INIT_COUNT, 0xFFFFFFFFu);
}

uint32_t lapic_timer_current(void) {
    if (g_lapic == 0) {
        lapic_halt("lapic_timer_current before init_lapic");
    }
    return lapic_read(LAPIC_CUR_COUNT);
}

int init_apic_timer(uint32_t freq_hz) {
    uint32_t end_count;
    uint32_t elapsed;
    uint32_t init_count;
    uint64_t ticks_per_sec;

    if (g_lapic == 0 || freq_hz == 0) {
        return -1;
    }

    /* Interrupts are still off here; calibration needs a quiet window. */
    lapic_timer_stop();

    if (pit_ch2_oneshot_start(PIT_CALIBRATE_MS) != 0) {
        return -1;
    }

    lapic_timer_calib_start();
    while (!pit_ch2_expired()) {
        cpu_pause();
    }

    end_count = lapic_timer_current();
    pit_ch2_stop();
    lapic_timer_stop();

    elapsed = 0xFFFFFFFFu - end_count;
    if (elapsed == 0) {
        return -1;
    }

    ticks_per_sec = ((uint64_t)elapsed * 1000u) / (uint64_t)PIT_CALIBRATE_MS;
    init_count = (uint32_t)(ticks_per_sec / (uint64_t)freq_hz);
    if (init_count == 0) {
        return -1;
    }

    g_apic_timer_init_count = init_count;
    timer_set_hz(freq_hz);
    lapic_timer_start(init_count, APIC_TIMER_VECTOR);
    ksuccess("APIC timer: periodic vec=%u init_count=%u hz=%u\n", (unsigned int)APIC_TIMER_VECTOR,
             init_count, freq_hz);
    return 0;
}

void apic_timer_start_calibrated(void) {
    if (g_apic_timer_init_count == 0) {
        return;
    }
    lapic_timer_start(g_apic_timer_init_count, APIC_TIMER_VECTOR);
}

int apic_timer_ready(void) {
    return g_apic_timer_init_count != 0;
}
