#ifndef HARNESS_SERIAL_H
#define HARNESS_SERIAL_H

#include <stddef.h>
#include <stdarg.h>

void serial_init(void);
void serial_putc(char character);
void serial_write(const char *text);
void kprintf(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif /* HARNESS_SERIAL_H */
