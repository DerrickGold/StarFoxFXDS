from pathlib import Path
import json
import os
import re
import sys
d=Path(sys.argv[1])
decode=Path("snesrecomp-go/internal/cpu65816/decoder.go").read_text()
timer=Path("../snesrecomp/runner/src/snes/interp816.c").read_text()
base=list(map(int,re.findall(r'\d+',timer.split("cyclesPerOpcode[256] = {")[1].split("};")[0])))
assert len(base)==256
data={}
for n,op,mode,l in re.findall(r'set\((0x[0-9A-F]+), "([A-Z0-9]+)", (\w+), (\d+)\)',decode):
 data.setdefault(int(n,16),(op,mode,int(l)))
for n,op,l in re.findall(r'\{(0x[0-9A-F]+), "(\w+)", length([MX])\}',decode):
 data[int(n,16)]=(op,'IMM',l)
assert len(data)==256, "Incomplete decoder metadata"
with (d/'timing.h').open('w') as out:
 print("static const struct timing { unsigned char len,ticks,bus,flags; } costs[4][256]={",file=out)
 for mx in range(4):
  m,x=mx>>1,mx&1
  print("{",file=out)
  for n in range(256):
   op,mode,l=data.get(n,("UNKNOWN","IMP",1))
   if l in ['M','X']:l=2+(1-(m if l=='M' else x))
   t=base[n]
   arith=op in 'ADC AND BIT CMP EOR LDA ORA SBC STA STZ'.split()
   index=op in 'LDX LDY STX STY CPX CPY'.split()
   modify=op in 'TRB TSB INC DEC LSR ASL ROL ROR'.split() and mode!='ACC'
   test=op in 'BNE BEQ BCC BCS BMI BPL BVC BVS'.split()
   stop=test or op in 'JSR JSL JMP BRA BRL RTI RTS RTL COP BRK WAI STP PLP XCE UNKNOWN'.split()
   direct=mode in 'DP DPX DPY DPINDIR INDIRDPX INDIRY INDIRL INDIRLY'.split()
   idx_read=mode in ('INDIRY','ABSX','ABSY') and (arith or index) and not op.startswith("ST")
   bus=0
   if arith or index or modify:
    wide=(1-m if not index else 1-x)
    t+=wide*(1+modify)
    if idx_read and not x:t+=1
    if mode!='IMM':bus=(1+modify)*(1+wide)
    if mode in ('DPINDIR','INDIRDPX','INDIRY','STKIY'):bus+=2
    if mode in ('INDIRLY','INDIRL'):bus+=3
   if op in ('PHA','PLA','PHX','PLX','PHY','PLY'):
    w=1-(m if op.endswith('A') else x)
    t+=w;bus=1+w
   if op in ('PHD','PLD','PER','PEA','JSR','RTS'):bus=2
   if op in ('JSL','RTL'):bus=3
   if op=='RTI': t+=1;bus=4
   if op in ('PHB','PLB','PHK','PLP','PHP'):bus=1
   flags=stop|test*2|direct*4|((mode in ('ABS','ABSX','ABSY') and arith)*8)|(idx_read and x)*16
   print(f"{{{l},{t},{bus},{flags}}},",file=out)
  print("},",file=out)
 print("};",file=out)


def check_clocks(path):
    fields = "pc mx end exit_mx ops base direct_page io_rebate taken stop uncertain".split()
    rows = {}
    report = json.loads(Path(path).read_text())
    if report.get("version") != 1:
        raise ValueError("Expected clock report version 1")
    for row in report["blocks"]:
        for field in fields:
            value = row[field]
            if field in ("stop", "uncertain"):
                valid = type(value) is bool
            else:
                valid = type(value) is int and 0 <= value <= 0xffffffff
            if not valid:
                raise ValueError(f"Invalid clock field {field}: {value}")
        key = row["pc"], row["mx"]
        if (key in rows or row["pc"] > 0xffffff or row["end"] <= row["pc"] or
                max(row["mx"], row["exit_mx"]) > 3 or not row["ops"]):
            raise ValueError(f"Duplicate or invalid clock block {key}")
        rows[key] = row

    with (d / "clock_rows.h").open("w") as out:
        print("static const struct clock_row { unsigned " + ", ".join(fields) +
              "; } clock_rows[] = {", file=out)
        for key in sorted(rows):
            print("{" + ",".join(str(int(rows[key][field])) for field in fields) + "},", file=out)
        if not rows:
            print("{0},", file=out)
        print("};", file=out)
        print(f"static const unsigned clock_row_count = {len(rows)};", file=out)

    # Instrument the private patched adapter only. Refuse an unexpected patch shape.
    source = d / "diag.c"
    text = source.read_text()
    for old, new in (("static unsigned measure(", "static unsigned measure_decode("),
                     ("static unsigned measured_pc,", '#include "clock_check.h"\nstatic unsigned measured_pc,')):
        if text.count(old) != 1:
            raise ValueError(f"Missing or ambiguous diagnostic anchor {old}")
        text = text.replace(old, new)
    source.write_text(text)

if os.environ.get("SF_CLOCK_REPORT"):
    check_clocks(os.environ["SF_CLOCK_REPORT"])
