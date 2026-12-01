#include <kernel/fb.h>
#include <kernel/io.h>
#include <kernel/ioapic.h>
#include <kernel/kbd.h>
#include <kernel/serial.h>
#include <kernel/spinlock.h>

#define KBD_DATA 0x60
#define KBD_STATUS 0x64

#define KBD_STAT_OBF (1u << 0)

#define KBD_BUF_SIZE 256

static char kbd_buf[KBD_BUF_SIZE];
static uint32_t kbd_head;
static uint32_t kbd_tail;
static uint32_t kbd_count;
static spinlock_t kbd_lock = SPINLOCK_INIT;

static int kbd_shift;
static int kbd_e0;

/* Set 1 scancodes, 0 = ignore. Plain (unshifted) layer. */
static const char kbd_plain[128] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5',
    [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0A] = '9', [0x0B] = '0',
    [0x0C] = '-', [0x0D] = '=', [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't',
    [0x15] = 'y', [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p',
    [0x1A] = '[', [0x1B] = ']', [0x1C] = '\n',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g',
    [0x23] = 'h', [0x24] = 'j', [0x25] = 'k', [0x26] = 'l',
    [0x27] = ';', [0x28] = '\'', [0x29] = '`',
    [0x2B] = '\\',
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b',
    [0x31] = 'n', [0x32] = 'm',
    [0x33] = ',', [0x34] = '.', [0x35] = '/',
    [0x37] = '*', [0x39] = ' ',
};

/* Shifted layer (letters handled by case flip below). */
static const char kbd_shifted[128] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$', [0x06] = '%',
    [0x07] = '^', [0x08] = '&', [0x09] = '*', [0x0A] = '(', [0x0B] = ')',
    [0x0C] = '_', [0x0D] = '+', [0x0E] = '\b', [0x0F] = '\t',
    [0x1A] = '{', [0x1B] = '}', [0x1C] = '\n',
    [0x27] = ':', [0x28] = '"', [0x29] = '~',
    [0x2B] = '|',
    [0x33] = '<', [0x34] = '>', [0x35] = '?',
    [0x37] = '*', [0x39] = ' ',
};

static void kbd_push(char c) {
    uint64_t flags = spin_lock_irqsave(&kbd_lock);

    if (kbd_count < KBD_BUF_SIZE) {
        kbd_buf[kbd_head] = c;
        kbd_head = (kbd_head + 1) % KBD_BUF_SIZE;
        kbd_count++;
    }
    spin_unlock_irqrestore(&kbd_lock, flags);
}

int kbd_getc(void) {
    char c;
    uint64_t flags = spin_lock_irqsave(&kbd_lock);

    if (kbd_count == 0) {
        spin_unlock_irqrestore(&kbd_lock, flags);
        return -1;
    }
    c = kbd_buf[kbd_tail];
    kbd_tail = (kbd_tail + 1) % KBD_BUF_SIZE;
    kbd_count--;
    spin_unlock_irqrestore(&kbd_lock, flags);
    return (unsigned char)c;
}

static void kbd_echo(char c) {
    /* Single kprintf per keystroke: one print_lock critical section. */
    if (c == '\b') {
        kprintf("\b \b");
    } else {
        kprintf("%c", c);
    }
}

static void kbd_handle_code(uint8_t sc) {
    char c;

    if (sc == 0xE0) {
        kbd_e0 = 1;
        return;
    }

    if (kbd_e0) {
        kbd_e0 = 0;
        /* E0 release or arrows/numpad extras: only numpad Enter and '/'. */
        if ((sc & 0x7F) == 0x1C && !(sc & 0x80)) {
            kbd_push('\n');
            kbd_echo('\n');
        } else if (sc == 0x35) {
            kbd_push('/');
            kbd_echo('/');
        }
        return;
    }

    if (sc & 0x80) {
        /* Release: only shift state matters. */
        sc &= 0x7F;
        if (sc == 0x2A || sc == 0x36) {
            kbd_shift = 0;
        }
        return;
    }

    if (sc == 0x2A || sc == 0x36) {
        kbd_shift = 1;
        return;
    }
    if (sc >= 128) {
        return;
    }

    c = kbd_shift ? kbd_shifted[sc] : kbd_plain[sc];
    if (c == 0) {
        /* Shifted letters come from the plain layer. */
        c = kbd_plain[sc];
        if (c >= 'a' && c <= 'z' && kbd_shift) {
            c = (char)(c - 'a' + 'A');
        }
    }
    if (c == 0) {
        return;
    }

    kbd_push(c);
    kbd_echo(c);
}

void handler_kbd(void) {
    uint8_t sc;

    /* The controller latches one byte; reading 0x60 deasserts the IRQ. */
    sc = inb(KBD_DATA);
    kbd_handle_code(sc);
    irq_eoi(KBD_ISA_IRQ);
}

void init_kbd(void) {
    /* Drain anything typed during firmware/boot. */
    while (inb(KBD_STATUS) & KBD_STAT_OBF) {
        (void)inb(KBD_DATA);
    }
    kbd_head = 0;
    kbd_tail = 0;
    kbd_count = 0;
    kbd_shift = 0;
    kbd_e0 = 0;
}
