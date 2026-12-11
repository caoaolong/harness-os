/* HarnessOS ring-3 shell: line input from the keyboard, built-in commands.
   Freestanding, no libc; syscalls go through int 0x80. */
#include <abi.h>

typedef unsigned long u64;
typedef long i64;

static inline i64 syscall3(i64 num, i64 a, i64 b, i64 c) {
    i64 r;

    __asm__ volatile("int $0x80"
                     : "=a"(r)
                     : "a"(num), "D"(a), "S"(b), "d"(c)
                     : "rcx", "r11", "memory");
    return r;
}

static inline i64 syscall1(i64 num, i64 a) {
    return syscall3(num, a, 0, 0);
}

static i64 u_write(int fd, const void *buf, u64 len) {
    return syscall3(SYS_WRITE, fd, (i64)(unsigned long)buf, (i64)len);
}

static i64 u_read(int fd, void *buf, u64 len) {
    return syscall3(SYS_READ, fd, (i64)(unsigned long)buf, (i64)len);
}

static void u_yield(void) {
    syscall1(SYS_YIELD, 0);
}

static void u_exit(int code) {
    syscall1(SYS_EXIT, code);
    for (;;) {
    }
}

static i64 u_getpid(void) {
    return syscall1(SYS_GETPID, 0);
}

static u64 u_uptime_ms(void) {
    return (u64)syscall1(SYS_UPTIME, 0);
}

static void u_ps(void) {
    syscall1(SYS_PS, 0);
}

static void u_clear(void) {
    syscall1(SYS_CLEAR, 0);
}

static u64 u_strlen(const char *s) {
    u64 n = 0;

    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static void u_puts(const char *s) {
    u_write(1, s, u_strlen(s));
}

static int u_strcmp(const char *a, const char *b) {
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int u_starts_with(const char *s, const char *prefix) {
    while (*prefix != '\0') {
        if (*s++ != *prefix++) {
            return 0;
        }
    }
    return 1;
}

static void u_put_u64(u64 value) {
    char digits[20];
    int count = 0;

    if (value == 0) {
        u_write(1, "0", 1);
        return;
    }
    while (value != 0 && count < (int)sizeof(digits)) {
        digits[count++] = (char)('0' + (value % 10));
        value /= 10;
    }
    while (count > 0) {
        char c = digits[--count];

        u_write(1, &c, 1);
    }
}

static void u_put_u64_3(u64 value) {
    char digits[3];
    int i;

    for (i = 2; i >= 0; i--) {
        digits[i] = (char)('0' + (value % 10));
        value /= 10;
    }
    u_write(1, digits, sizeof(digits));
}

static void u_put_hex(u64 value) {
    static const char hex[] = "0123456789abcdef";
    int i;
    int started = 0;

    for (i = 15; i >= 0; i--) {
        int digit = (int)((value >> (i * 4)) & 0xFu);

        if (digit != 0 || started || i == 0) {
            started = 1;
            u_write(1, &hex[digit], 1);
        }
    }
}

/* Physical memory picture: what the allocator still owns, and how much is
   pinned for the inference engine. Mirrors SYS_MEMINFO. */
static void u_mem(void) {
    harness_meminfo_t info;
    i64 rc = syscall3(SYS_MEMINFO, 0, (i64)(unsigned long)&info, 0);

    if (rc != 0) {
        u_puts("mem: unavailable\n");
        return;
    }

    u_puts("mem: free ");
    u_put_u64(info.free_pages);
    u_puts("/");
    u_put_u64(info.total_pages);
    u_puts(" pages (");
    u_put_u64(info.total_pages != 0 ? (info.free_pages * 100) / info.total_pages : 0);
    u_puts("%), page=");
    u_put_u64(info.page_size);
    u_puts("B\n");
    u_puts("mem: inference reserve ");
    u_put_u64(info.inference_size >> 20);
    u_puts(" MiB @ 0x");
    u_put_hex(info.inference_base);
    u_puts("\n");
}

static char g_line[128];

static void run_command(char *cmd) {
    while (*cmd == ' ' || *cmd == '\t') {
        cmd++;
    }
    if (*cmd == '\0') {
        return;
    }

    if (u_strcmp(cmd, "help") == 0) {
        u_puts("commands: help echo uptime pid ps mem clear exit\n");
    } else if (u_starts_with(cmd, "echo ")) {
        u_puts(cmd + 5);
        u_puts("\n");
    } else if (u_strcmp(cmd, "echo") == 0) {
        u_puts("\n");
    } else if (u_strcmp(cmd, "uptime") == 0) {
        u64 ms = u_uptime_ms();

        u_puts("uptime ");
        u_put_u64(ms / 1000);
        u_puts(".");
        u_put_u64_3(ms % 1000);
        u_puts("s\n");
    } else if (u_strcmp(cmd, "pid") == 0) {
        u_puts("pid ");
        u_put_u64((u64)u_getpid());
        u_puts("\n");
    } else if (u_strcmp(cmd, "ps") == 0) {
        u_ps();
    } else if (u_strcmp(cmd, "mem") == 0) {
        u_mem();
    } else if (u_strcmp(cmd, "clear") == 0) {
        u_clear();
    } else if (u_strcmp(cmd, "exit") == 0) {
        u_puts("bye\n");
        u_exit(0);
    } else {
        u_puts("unknown command: ");
        u_puts(cmd);
        u_puts("\n");
    }
}

__attribute__((section(".text.start"), noreturn)) void _start(void) {
    /* Wipe the kernel boot log so the shell opens on a clean screen. */
    u_clear();
    u_puts("HarnessOS shell (ring 3)\n");
    u_puts("type 'help' for commands\n");

    for (;;) {
        char c;
        int len = 0;

        u_puts("harness> ");
        for (;;) {
            i64 n = u_read(0, &c, 1);

            if (n <= 0) {
                u_yield();
                continue;
            }
            if (c == '\n') {
                break;
            }
            if (c == '\b') {
                if (len > 0) {
                    len--;
                }
                continue;
            }
            if (c == '\t') {
                c = ' ';
            }
            if (len < (int)sizeof(g_line) - 1) {
                g_line[len++] = c;
            }
        }
        g_line[len] = '\0';
        run_command(g_line);
    }
}
