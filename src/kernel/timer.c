#include <kernel/ioapic.h>
#include <kernel/lapic.h>
#include <kernel/pic.h>
#include <kernel/pit.h>
#include <kernel/serial.h>
#include <kernel/smp.h>
#include <kernel/timer.h>

static uint32_t g_timer_hz = PIT_DEFAULT_HZ;

volatile uint64_t jiffies;

/* Per-CPU tick counters, indexed by APIC ID. BSP also drives jiffies. */
static volatile uint64_t g_cpu_ticks[256];

void timer_set_hz(uint32_t hz) {
    if (hz == 0) {
        hz = PIT_DEFAULT_HZ;
    }
    g_timer_hz = hz;
}

uint32_t timer_hz(void) {
    return g_timer_hz;
}

uint64_t jiffies_to_ms(uint64_t jf) {
    return (jf * 1000ull) / (uint64_t)g_timer_hz;
}

uint64_t uptime_ms(void) {
    return jiffies_to_ms(jiffies);
}

uint64_t cpu_ticks(uint8_t apic_id) {
    return g_cpu_ticks[apic_id];
}

void handler_timer(void) {
    uint32_t id = 0;

    /* Without a LAPIC there is only the BSP; keep its ticks flowing. */
    if (lapic_ready()) {
        id = lapic_id();
    }
    g_cpu_ticks[(uint8_t)id]++;

    if (!lapic_ready() || id == lapic_bsp_id()) {
        jiffies++;

        /* One line every 10 seconds proves IRQs flow end to end. */
        if (jiffies % ((uint64_t)g_timer_hz * 10u) == 0) {
            unsigned int i;

            ksuccess("uptime %us, timer irq alive (ticks:", (unsigned int)(jiffies / g_timer_hz));
            for (i = 1; i < smp_cpu_count(); i++) {
                kprintf(" AP%u=%u", smp_cpu_apic_id(i),
                        (unsigned int)g_cpu_ticks[smp_cpu_apic_id(i)]);
            }
            kprintf(")\n");
        }
    }

    irq_eoi(0);
}
