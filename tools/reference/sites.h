#ifndef STARFOX_REFERENCE_SITES_H
#define STARFOX_REFERENCE_SITES_H

#include <stdint.h>

/* Entry is a GSU guest address. The two offsets identify CPU instructions
 * in the unmodified LoROM image. The overlap site runs from relocated WRAM. */
struct checkpoint {
    const char *name;
    unsigned entry, offset, after;
};

static const struct checkpoint sites[] = {
    {"unpack",  0x01b301, 0x162b2, 0x162ca},
    {"basis",   0x018295, 0x1b9aa, 0x1b9ae},
    {"matrix1", 0x01823e, 0x17c20, 0x17c24},
    {"matrix2", 0x01823e, 0x1b96e, 0x1b972},
    {"overlap", 0x01ac1d, 0x11d94, 0x11db4},
    {"word",    0x01d68b, 0x16225, 0x16229},
    {"v81aa",   0x0181aa, 0x17d10, 0x17d14},
};

enum { ROM_BYTES = 1048576, REG_BYTES = 64, RAM_BYTES = 32768 };

static unsigned word(const uint8_t *p) {
    return p[0] | ((unsigned)p[1] << 8);
}

#endif
