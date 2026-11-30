#include <kernel/memory/bitmap.h>

void bitmap_init(bitmap_t *bm, uint8_t *storage, uint64_t bit_count) {
    uint64_t i;
    uint64_t bytes = (bit_count + 7) / 8;

    bm->bits = storage;
    bm->size = bit_count;
    for (i = 0; i < bytes; i++) {
        storage[i] = 0;
    }
}

void bitmap_set_all(bitmap_t *bm, int value) {
    uint64_t i;
    uint64_t bytes = (bm->size + 7) / 8;
    uint8_t fill = value ? 0xFF : 0x00;

    for (i = 0; i < bytes; i++) {
        bm->bits[i] = fill;
    }
}

void bitmap_set(bitmap_t *bm, uint64_t index) {
    if (index < bm->size) {
        bm->bits[index / 8] |= (uint8_t)(1u << (index % 8));
    }
}

void bitmap_clear(bitmap_t *bm, uint64_t index) {
    if (index < bm->size) {
        bm->bits[index / 8] &= (uint8_t)~(1u << (index % 8));
    }
}

int bitmap_test(const bitmap_t *bm, uint64_t index) {
    if (index >= bm->size) {
        return 1;
    }
    return (bm->bits[index / 8] & (1u << (index % 8))) != 0;
}

uint64_t bitmap_find_first_clear(const bitmap_t *bm) {
    uint64_t i;
    uint64_t bytes = (bm->size + 7) / 8;

    for (i = 0; i < bytes; i++) {
        uint8_t byte = bm->bits[i];
        int bit;

        if (byte == 0xFF) {
            continue;
        }
        for (bit = 0; bit < 8; bit++) {
            uint64_t index = i * 8 + (uint64_t)bit;
            if (index >= bm->size) {
                return (uint64_t)-1;
            }
            if ((byte & (1u << bit)) == 0) {
                return index;
            }
        }
    }
    return (uint64_t)-1;
}
