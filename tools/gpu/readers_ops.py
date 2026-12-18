#!/usr/bin/env python3
"""Host only. Copy snesrecomp/gsu_ops.h for tools/gpu/readers.sh and
report every Super FX RAM access in its helpers to the reader census.
Stop if any expected helper changed, rather than miss an access."""
import sys

source, target = sys.argv[1], sys.argv[2]
with open(source) as f:
    text = f.read()


def after(anchor, code):
    global text
    if text.count(anchor) != 1:
        sys.exit("readers_ops.py: expected one occurrence of " + repr(anchor))
    text = text.replace(anchor, anchor + code)


after("static inline uint16_t fx_ram_even_word(const uint8_t *p) {\n",
      "    readers_ram(p, 2, 0);\n")
after("static inline void fx_ram_store_even_word(uint8_t *p, uint16_t v) {\n",
      "    readers_ram(p, 2, 1);\n")
after("static inline uint16_t fx_ram_word(const uint8_t *bank, unsigned i) {\n",
      "    readers_ram(bank + i, 1, 0);\n    readers_ram(bank + (i ^ 1u), 1, 0);\n")
after("static inline void fx_ram_store_word(uint8_t *bank, unsigned i, uint16_t v) {\n",
      "    readers_ram(bank + i, 1, 1);\n    readers_ram(bank + (i ^ 1u), 1, 1);\n")
after("static inline uint32_t fx_ram_read_pair(const uint8_t *bank, unsigned src, unsigned mask) {\n",
      "    readers_pair(bank, src, mask, 0, 0);\n")
after("static inline uint32_t fx_ram_copy_pair(uint8_t *bank, unsigned src, unsigned dst, unsigned mask) {\n",
      "    readers_pair(bank, src, mask, dst, 1);\n")
after("static inline uint16_t fx_load(SrGsu *g, uint16_t addr, bool byte) {\n",
      "    readers_word(g, addr, byte, 0);\n")
after("static inline void fx_store(SrGsu *g, uint16_t addr, uint16_t value, bool byte) {\n",
      "    readers_word(g, addr, byte, 1);\n")
# Every store of a fill happens once the loop reaches its first address.
after("    const uint16_t value = g->r[0];\n    uint16_t x = g->r[reg];\n",
      "    readers_fill(bank, x, stores, mask);\n")
after('#include "snesrecomp/gsu.h"\n', '#include "readers_ram.h"\n')
# Any other direct use of board RAM would escape the census.
for marker, expected in (("g->ram[", 4), ("bank[", 18), ("memset(", 3), ("g->ram +", 2)):
    if text.count(marker) != expected:
        sys.exit("readers_ops.py: unexpected direct RAM uses of " + marker +
                 ": %d" % text.count(marker))
with open(target, "w") as f:
    f.write(text)
