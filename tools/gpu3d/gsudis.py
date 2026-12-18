#!/usr/bin/env python3
"""Linear Super FX (GSU) disassembler for reading the renderer by hand.

Usage: python3 tools/gpu3d/gsudis.py sf.sfc BB:AAAA [count]

Reads the player's LoROM image (bank BB, address AAAA, $8000-$FFFF) and
prints COUNT instructions (default 64). ALT1/ALT2/ALT3 and the WITH/B flag
are tracked across one instruction as the GSU does. Nothing is written.
Delay slots are not marked; branches and JMP/LJMP execute the next byte.
"""
import sys

BRANCH = {0x05: "BRA", 0x06: "BGE", 0x07: "BLT", 0x08: "BNE", 0x09: "BEQ", 0x0A: "BPL",
          0x0B: "BMI", 0x0C: "BCC", 0x0D: "BCS", 0x0E: "BVC", 0x0F: "BVS"}


def offset(bank, addr):
    return (bank & 0x3F) * 0x8000 + (addr & 0x7FFF)


def disasm(rom, bank, addr, count):
    alt = 0
    b_flag = False
    out = []
    for _ in range(count):
        start = addr
        op = rom[offset(bank, addr)]
        addr = (addr + 1) & 0xFFFF

        def imm8():
            nonlocal addr
            v = rom[offset(bank, addr)]
            addr = (addr + 1) & 0xFFFF
            return v

        def imm16():
            lo = imm8()
            return lo | imm8() << 8

        n = op & 15
        text = None
        keep = False
        if op == 0x00: text = "STOP"
        elif op == 0x01: text = "NOP"
        elif op == 0x02: text = "CACHE"
        elif op == 0x03: text = "LSR"
        elif op == 0x04: text = "ROL"
        elif op in BRANCH:
            e = imm8()
            e = e - 256 if e >= 128 else e
            text = "%s $%04X" % (BRANCH[op], (addr + e) & 0xFFFF)
        elif 0x10 <= op <= 0x1F: text = ("MOVE R%d,Rs" % n) if b_flag else "TO R%d" % n
        elif 0x20 <= op <= 0x2F:
            text = "WITH R%d" % n
            b_flag = True
            keep = True
        elif 0x30 <= op <= 0x3B: text = ("STB (R%d)" if alt == 1 else "STW (R%d)") % n
        elif op == 0x3C: text = "LOOP"
        elif op in (0x3D, 0x3E, 0x3F):
            alt = op - 0x3C
            text = "ALT%d" % alt
            out.append("%02X:%04X  %s" % (bank, start, text))
            continue
        elif 0x40 <= op <= 0x4B: text = ("LDB (R%d)" if alt == 1 else "LDW (R%d)") % n
        elif op == 0x4C: text = "RPIX" if alt == 1 else "PLOT"
        elif op == 0x4D: text = "SWAP"
        elif op == 0x4E: text = "CMODE" if alt == 1 else "COLOR"
        elif op == 0x4F: text = "NOT"
        elif 0x50 <= op <= 0x5F: text = ["ADD R%d", "ADC R%d", "ADD #%d", "ADC #%d"][alt] % n
        elif 0x60 <= op <= 0x6F: text = ["SUB R%d", "SBC R%d", "SUB #%d", "CMP R%d"][alt] % n
        elif op == 0x70: text = "MERGE"
        elif 0x71 <= op <= 0x7F: text = ["AND R%d", "BIC R%d", "AND #%d", "BIC #%d"][alt] % n
        elif 0x80 <= op <= 0x8F: text = ["MULT R%d", "UMULT R%d", "MULT #%d", "UMULT #%d"][alt] % n
        elif op == 0x90: text = "SBK"
        elif 0x91 <= op <= 0x94: text = "LINK #%d" % n
        elif op == 0x95: text = "SEX"
        elif op == 0x96: text = "DIV2" if alt == 1 else "ASR"
        elif op == 0x97: text = "ROR"
        elif 0x98 <= op <= 0x9D: text = ("LJMP R%d" if alt == 1 else "JMP R%d") % n
        elif op == 0x9E: text = "LOB"
        elif op == 0x9F: text = "LMULT" if alt == 1 else "FMULT"
        elif 0xA0 <= op <= 0xAF:
            v = imm8()
            if alt == 1: text = "LMS R%d,($%04X)" % (n, v * 2)
            elif alt == 2: text = "SMS ($%04X),R%d" % (v * 2, n)
            else: text = "IBT R%d,#$%02X" % (n, v)
        elif 0xB0 <= op <= 0xBF: text = ("MOVES Rd,R%d" % n) if b_flag else "FROM R%d" % n
        elif op == 0xC0: text = "HIB"
        elif 0xC1 <= op <= 0xCF: text = ["OR R%d", "XOR R%d", "OR #%d", "XOR #%d"][alt] % n
        elif 0xD0 <= op <= 0xDE: text = "INC R%d" % n
        elif op == 0xDF: text = ["GETC", "GETC", "RAMB", "ROMB"][alt]
        elif 0xE0 <= op <= 0xEE: text = "DEC R%d" % n
        elif op == 0xEF: text = ["GETB", "GETBH", "GETBL", "GETBS"][alt]
        elif 0xF0 <= op <= 0xFF:
            v = imm16()
            if alt == 1: text = "LM R%d,($%04X)" % (n, v)
            elif alt == 2: text = "SM ($%04X),R%d" % (v, n)
            else: text = "IWT R%d,#$%04X" % (n, v)
        raw = " ".join("%02X" % rom[offset(bank, a)] for a in range(start, addr if addr > start else start + 1))
        out.append("%02X:%04X  %-10s %s" % (bank, start, raw, text))
        if not keep:
            b_flag = False
        alt = 0
    return out


def main():
    rom = open(sys.argv[1], "rb").read()
    bank, addr = (int(x, 16) for x in sys.argv[2].split(":"))
    count = int(sys.argv[3]) if len(sys.argv) > 3 else 64
    print("\n".join(disasm(rom, bank, addr, count)))


if __name__ == "__main__":
    main()
