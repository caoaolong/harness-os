#include <kernel/bootinfo.h>
#include <kernel/config.h>
#include <kernel/serial.h>

boot_config_t g_boot_config;

/* Keep in sync with the loader (BootConfig.c BOOT_CONFIG_MAX_SIZE). */
#define CFG_MAX_SIZE 16384ULL
#define CFG_IDENTITY_LIMIT 0x100000000ULL

static int cfg_is_ws(char c) {
    return c == ' ' || c == '\t';
}

static void cfg_copy(char *dst, uint32_t dst_size, const char *s, uint32_t n) {
    uint32_t i;

    if (dst_size == 0) {
        return;
    }
    if (n >= dst_size) {
        n = dst_size - 1;
    }
    for (i = 0; i < n; i++) {
        dst[i] = s[i];
    }
    dst[n] = '\0';
}

static int cfg_eq(const char *a, const char *b, uint32_t n) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return b[n] == '\0';
}

static void cfg_set_defaults(void) {
    uint32_t i;
    char *raw = (char *)&g_boot_config;

    for (i = 0; i < sizeof(g_boot_config); i++) {
        raw[i] = 0;
    }
    cfg_copy(g_boot_config.pmm, sizeof(g_boot_config.pmm), "buddy", 5);
    cfg_copy(g_boot_config.debug, sizeof(g_boot_config.debug), "serial", 6);
    g_boot_config.timeout = 3;
}

/* Parse "256M" / "1G" / "4096K" / plain bytes; garbage yields 0 (auto). */
static uint64_t cfg_parse_size(const char *s, const char *end) {
    uint64_t value = 0;
    uint64_t mult = 1;
    const char *p = s;

    while (p < end && *p >= '0' && *p <= '9') {
        value = value * 10 + (uint64_t)(*p - '0');
        if (value > (CFG_IDENTITY_LIMIT >> 10)) {
            return 0;
        }
        p++;
    }
    if (p < end) {
        if (*p == 'K' || *p == 'k') {
            mult = 1024ULL;
            p++;
        } else if (*p == 'M' || *p == 'm') {
            mult = 1024ULL * 1024ULL;
            p++;
        } else if (*p == 'G' || *p == 'g') {
            mult = 1024ULL * 1024ULL * 1024ULL;
            p++;
        } else {
            return 0;
        }
    }
    if (p != end || value > CFG_IDENTITY_LIMIT / mult) {
        return 0;
    }
    return value * mult;
}

static void cfg_parse_kv(const char *s, const char *end) {
    const char *eq = s;
    const char *ks = s;
    const char *ke;
    const char *vs;
    const char *ve;
    uint32_t kn;
    uint32_t i;
    int v;

    while (eq < end && *eq != '=') {
        eq++;
    }
    if (eq == end) {
        return;
    }

    ke = eq;
    while (ke > ks && cfg_is_ws(ke[-1])) {
        ke--;
    }
    kn = (uint32_t)(ke - ks);

    vs = eq + 1;
    while (vs < end && cfg_is_ws(*vs)) {
        vs++;
    }
    ve = end;
    while (ve > vs && (cfg_is_ws(ve[-1]) || ve[-1] == '\r')) {
        ve--;
    }

    if (kn == 3 && cfg_eq(ks, "pmm", 3)) {
        cfg_copy(g_boot_config.pmm, sizeof(g_boot_config.pmm), vs,
                 (uint32_t)(ve - vs));
    } else if (kn == 17 && cfg_eq(ks, "inference_reserve", 17)) {
        g_boot_config.inference_reserve_size = cfg_parse_size(vs, ve);
    } else if (kn == 5 && cfg_eq(ks, "debug", 5)) {
        cfg_copy(g_boot_config.debug, sizeof(g_boot_config.debug), vs,
                 (uint32_t)(ve - vs));
    } else if (kn == 7 && cfg_eq(ks, "timeout", 7)) {
        v = 0;
        for (i = 0; (vs + i) < ve && vs[i] >= '0' && vs[i] <= '9'; i++) {
            v = v * 10 + (vs[i] - '0');
            if (v > 300) {
                v = 300;
                break;
            }
        }
        g_boot_config.timeout = v;
    }
    /* Unknown keys are ignored. */
}

void parse_boot_config(const harness_boot_info_t *boot) {
    const char *buf;
    const char *end;
    const char *line;
    const char *ls;

    cfg_set_defaults();

    if (boot != 0 && boot->magic == HARNESS_BOOT_INFO_MAGIC &&
        boot->config_addr != 0 && boot->config_size != 0 &&
        boot->config_size <= CFG_MAX_SIZE &&
        boot->config_addr + boot->config_size <= CFG_IDENTITY_LIMIT) {
        buf = (const char *)(uintptr_t)boot->config_addr;
        end = buf + boot->config_size;

        line = buf;
        for (ls = buf; ls <= end; ls++) {
            const char *le;
            const char *p;

            if (ls != end && *ls != '\n') {
                continue;
            }

            le = ls;
            if (le > line && le[-1] == '\r') {
                le--;
            }

            p = line;
            while (p < le && cfg_is_ws(*p)) {
                p++;
            }
            if (p == le || *p == '#') {
                line = ls + 1;
                continue;
            }

            while (le > p && cfg_is_ws(le[-1])) {
                le--;
            }

            cfg_parse_kv(p, le);
            line = ls + 1;
        }

        g_boot_config.present = 1;
    }
}

void boot_config_summary(void) {
    if (!g_boot_config.present) {
        ksuccess("config: no harness.cfg, using builtin defaults (pmm=bitmap)\n");
        return;
    }

    if (g_boot_config.inference_reserve_size != 0) {
        ksuccess("config: pmm=%s inference_reserve=%uMiB debug=%s timeout=%u\n",
                 g_boot_config.pmm,
                 (unsigned int)(g_boot_config.inference_reserve_size >> 20),
                 g_boot_config.debug, g_boot_config.timeout);
    } else {
        ksuccess("config: pmm=%s inference_reserve=auto debug=%s timeout=%u\n",
                 g_boot_config.pmm, g_boot_config.debug, g_boot_config.timeout);
    }

    if (!cfg_eq(g_boot_config.pmm, "buddy", 5) &&
        !cfg_eq(g_boot_config.pmm, "bitmap", 6)) {
        ksuccess("config: unknown pmm '%s', PMM will fall back to buddy\n",
                 g_boot_config.pmm);
    }
}
