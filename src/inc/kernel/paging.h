#ifndef HARNESS_PAGING_H
#define HARNESS_PAGING_H

#include <stdint.h>

void paging_init(void);
int long_mode_active(void);
void cpu_relax(void);

#endif /* HARNESS_PAGING_H */
