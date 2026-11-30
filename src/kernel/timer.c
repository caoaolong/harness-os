#include <kernel/pic.h>
#include <kernel/pit.h>
#include <kernel/serial.h>
#include <kernel/timer.h>

static uint32_t g_timer_hz = PIT_DEFAULT_HZ;

volatile uint64_t jiffies;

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

void handler_timer(void) {
    jiffies++;

    /* One line every 10 seconds proves IRQs flow end to end. */
    if (jiffies % ((uint64_t)g_timer_hz * 10u) == 0) {
        ksuccess("uptime %us, timer irq alive\n", (unsigned int)(jiffies / g_timer_hz));
    }

    pic_eoi(0);
}
