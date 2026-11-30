#ifndef HARNESS_SERIAL_H
#define HARNESS_SERIAL_H

#include <stddef.h>
#include <stdarg.h>

void serial_init(void);
void serial_putc(char character);
void serial_write(const char *text);
void kprintf(const char *format, ...) __attribute__((format(printf, 1, 2)));

/* Unified log records: green [SUCCESS] / red [FAILURE] (ANSI colors). */
#define LOG_GREEN "\033[32m"
#define LOG_RED "\033[31m"
#define LOG_RESET "\033[0m"

void ksuccess(const char *format, ...) __attribute__((format(printf, 1, 2)));
void kfailure(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif /* HARNESS_SERIAL_H */
