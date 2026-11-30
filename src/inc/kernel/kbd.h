#ifndef HARNESS_KBD_H
#define HARNESS_KBD_H

#include <stdint.h>

#define KBD_ISA_IRQ 1
#define KBD_VECTOR 33

/* Drain stale controller output; call after the IDT is up, before sti. */
void init_kbd(void);

/* IRQ1 handler: scancode -> ASCII, echo, buffer, EOI. */
void handler_kbd(void);

/* Non-blocking read from the key buffer; -1 when empty. */
int kbd_getc(void);

#endif /* HARNESS_KBD_H */
