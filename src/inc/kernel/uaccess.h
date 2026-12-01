#ifndef HARNESS_UACCESS_H
#define HARNESS_UACCESS_H

#include <stdint.h>

/* Copy across the user/kernel boundary. Both return 0 on success and -1
   when the range leaves the user window or a page is not mapped. */
int copy_from_user(void *dst, const void *usrc, uint64_t len);
int copy_to_user(void *udst, const void *src, uint64_t len);

#endif /* HARNESS_UACCESS_H */
