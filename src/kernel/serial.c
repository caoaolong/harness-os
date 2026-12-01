#include <kernel/fb.h>
#include <kernel/io.h>
#include <kernel/paging.h>
#include <kernel/serial.h>
#include <kernel/spinlock.h>

/* All console output funnels through kprintf/ksuccess/kfailure, so one
   IRQ-safe lock here serializes every CPU's serial + framebuffer writes. */
static spinlock_t print_lock = SPINLOCK_INIT;

#define COM1_BASE 0x3F8U
#define COM1_LSR (COM1_BASE + 5)
#define LSR_TRANSMIT_EMPTY (1U << 5)

static int hex_digit(unsigned int value) {
    return (value < 10) ? ('0' + value) : ('a' + value - 10);
}

void serial_init(void) {
    outb(COM1_BASE + 1, 0x00);       /* Disable UART interrupts. */
    outb(COM1_BASE + 3, 0x80);       /* Enable DLAB. */
    outb(COM1_BASE + 0, 0x01);       /* Divisor 1: 115200 baud. */
    outb(COM1_BASE + 1, 0x00);
    outb(COM1_BASE + 3, 0x03);       /* 8 data bits, no parity, 1 stop bit. */
    outb(COM1_BASE + 2, 0xC7);       /* Enable and clear FIFOs. */
    outb(COM1_BASE + 4, 0x0B);       /* DTR, RTS, OUT2. */
}

void serial_putc(char character) {
    while ((inb(COM1_LSR) & LSR_TRANSMIT_EMPTY) == 0) {
        cpu_relax();
    }
    outb(COM1_BASE, (uint8_t)character);
}

void serial_write(const char *text) {
    while (*text != '\0') {
        serial_putc(*text++);
    }
}

static void serial_emit(char character) {
    serial_putc(character);
}

static void fb_emit(char character) {
    /* No-op until fb_init(); serial-only machines keep working. */
    fb_putc(character);
}

static void kvprintf(void (*emit)(char), const char *format, va_list arguments) {
    while (*format != '\0') {
        if (*format != '%') {
            emit(*format++);
            continue;
        }

        ++format;
        switch (*format) {
        case 's': {
            const char *text = va_arg(arguments, const char *);

            if (text == 0) {
                text = "(null)";
            }
            while (*text != '\0') {
                emit(*text++);
            }
            break;
        }
        case 'c':
            emit((char)va_arg(arguments, int));
            break;
        case 'u': {
            unsigned int value = va_arg(arguments, unsigned int);
            char digits[10];
            size_t count = 0;
            do {
                digits[count++] = (char)('0' + value % 10);
                value /= 10;
            } while (value != 0);
            while (count != 0) {
                emit(digits[--count]);
            }
            break;
        }
        case 'x':
        case 'p': {
            uint64_t value;
            char digits[16];
            size_t count = 0;
            if (*format == 'p') {
                value = (uint64_t)(uintptr_t)va_arg(arguments, void *);
            } else {
                value = va_arg(arguments, unsigned int);
            }
            do {
                digits[count++] = (char)hex_digit((unsigned int)(value & 0xF));
                value >>= 4;
            } while (value != 0);
            while (count != 0) {
                emit(digits[--count]);
            }
            break;
        }
        case '%':
            emit('%');
            break;
        default:
            emit('%');
            emit(*format);
            break;
        }
        ++format;
    }
}

void kprintf(const char *format, ...) {
    va_list serial_args, fb_args;
    uint64_t flags = spin_lock_irqsave(&print_lock);

    va_start(serial_args, format);
    va_copy(fb_args, serial_args);
    kvprintf(serial_emit, format, serial_args);
    va_end(serial_args);
    kvprintf(fb_emit, format, fb_args);
    va_end(fb_args);

    spin_unlock_irqrestore(&print_lock, flags);
}

void ksuccess(const char *format, ...) {
    va_list serial_args, fb_args;
    uint64_t flags = spin_lock_irqsave(&print_lock);

    serial_write("[" LOG_GREEN "SUCCESS" LOG_RESET "] ");
    fb_set_color(FB_GREEN);
    fb_write("[SUCCESS] ");
    fb_set_color(FB_WHITE);

    va_start(serial_args, format);
    va_copy(fb_args, serial_args);
    kvprintf(serial_emit, format, serial_args);
    va_end(serial_args);
    kvprintf(fb_emit, format, fb_args);
    va_end(fb_args);

    spin_unlock_irqrestore(&print_lock, flags);
}

void kfailure(const char *format, ...) {
    va_list serial_args, fb_args;
    uint64_t flags = spin_lock_irqsave(&print_lock);

    serial_write("[" LOG_RED "FAILURE" LOG_RESET "] ");
    fb_set_color(FB_RED);
    fb_write("[FAILURE] ");
    fb_set_color(FB_WHITE);

    va_start(serial_args, format);
    va_copy(fb_args, serial_args);
    kvprintf(serial_emit, format, serial_args);
    va_end(serial_args);
    kvprintf(fb_emit, format, fb_args);
    va_end(fb_args);

    spin_unlock_irqrestore(&print_lock, flags);
}
