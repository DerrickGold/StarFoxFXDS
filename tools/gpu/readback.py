#!/usr/bin/env python3
"""Host only. Reads the outputs of tools/gpu/readback.sh.

  readback.py compare REF HOST CENSUS_STATE STATE AFTER THROUGH
      One line: does a scramble run reproduce the host log and the per-tick
      WRAM, OAM and CPU state of the census run? Flags are not restored by
      the scramble, so the Z, C, S and V bits of sfr= are compared apart.
  readback.py report DIR [PC]
      The tables of tools/gpu/README.md for the launch PC (default 01ac1d).

Addresses and PCs only label the measurement. Never prints ROM bytes."""
import collections
import csv
import os
import sys

FLAGS = 0x1e        # Z, C, S and V in SFR
PICTURE = 0x2c00    # first offset of the 224x192 4bpp picture at SCBR=11


def fields(line):
    return dict(p.split('=', 1) for p in line.split() if '=' in p)


def compare(ref, host, census_state, state, after, through):
    after, through = int(after), int(through)
    a = open(host).read().splitlines()
    b = open(ref).read().splitlines()
    if len(a) != len(b):
        print(f'host log has {len(a)} lines, reference {len(b)}')
        return
    diff = collections.OrderedDict()
    for x, y in zip(a, b):
        if x == y:
            continue
        fx, fy = fields(x), fields(y)
        t = int(fy.get('tick', fx.get('tick', '0')))
        for k in list(fy) + [k for k in fx if k not in fy]:
            if fx.get(k) == fy.get(k):
                continue
            if k == 'sfr' and not (int(fx[k], 16) ^ int(fy[k], 16)) & ~FLAGS:
                k = 'sfr flags'
            e = diff.setdefault(k, [0, 0, t])
            e[0] += 1
            e[1] += after < t <= through
    s = open(state).read().splitlines()
    c = open(census_state).read().splitlines()
    state_diff = collections.OrderedDict()
    if len(s) != len(c):
        state_diff['lines'] = [abs(len(s) - len(c)), 0, 0]
    for x, y in zip(s, c):
        if x == y:
            continue
        fx, fy = fields(x), fields(y)
        t = int(fy['tick'])
        for k in fy:
            if fx.get(k) != fy[k]:
                e = state_diff.setdefault(k, [0, 0, t])
                e[0] += 1
                e[1] += after < t <= through
    out = []
    for name, d in (('host', diff), ('state', state_diff)):
        for k, (n, w, t) in d.items():
            out.append(f'{name} {k} differs on {n} ticks ({w} in flight), first tick {t}')
    if not out:
        print('same')
    elif list(diff) == ['sfr flags'] and not state_diff:
        print('same apart from the scrambled flags at reports: ' + out[0])
    else:
        print('; '.join(out))


def runs(offsets, gap=1):
    res = []
    for o in sorted(offsets):
        if res and o - res[-1][1] <= gap:
            res[-1][1] = o
        else:
            res.append([o, o])
    return res


def fmt_runs(offsets, gap=1, limit=8):
    r = runs(offsets, gap)
    text = ', '.join(f'${a:04X}' if a == b else f'${a:04X}-${b:04X}' for a, b in r[:limit])
    return text + (f' and {len(r) - limit} more runs' if len(r) > limit else '')


def report(dir, pc='01ac1d'):
    pcs = {int(r['index']): r for r in csv.DictReader(open(os.path.join(dir, 'pcs.csv')))}
    index = next(i for i, r in pcs.items() if r['pc'] == pc)
    wc, rc = 3 + index, 4 + index

    def wname(c):
        return ('power-on', 'CPU', 'DMA')[c] if c < 3 else '$' + pcs[c - 3]['pc'][:2].upper() + ':' + pcs[c - 3]['pc'][2:].upper()

    def rname(c):
        return ('same launch', 'CPU', 'DMA', 'HDMA span')[c] if c < 4 else '$' + pcs[c - 4]['pc'][:2].upper() + ':' + pcs[c - 4]['pc'][2:].upper()

    lives = [r for r in csv.DictReader(open(os.path.join(dir, 'lives.csv')))]
    reads = [r for r in csv.DictReader(open(os.path.join(dir, 'reads.csv')))]

    print('## Launch PCs\n')
    print('| PC | launches (all / flight) | STOPs | instructions (all / flight) | pixels (all / flight) | ROM latches (all / flight) |')
    print('|---|---|---|---|---|---|')
    for i, r in sorted(pcs.items()):
        print(f"| ${r['pc'][:2].upper()}:{r['pc'][2:].upper()} | {int(r['launches']):,} / {int(r['launches_window']):,} | "
              f"{int(r['stops']):,} | {int(r['instructions']):,} / {int(r['instructions_window']):,} | "
              f"{int(r['pixels']):,} / {int(r['pixels_window']):,} | {int(r['rom_latches']):,} / {int(r['rom_latches_window']):,} |")

    # Item 1: renderer-written bytes outside the picture.
    mine = {int(r['offset'], 16): r for r in lives if int(r['writer']) == wc and int(r['offset'], 16) < PICTURE}
    rd = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0, 1 << 30, 0, set()]))
    for r in reads:
        o = int(r['offset'], 16)
        if int(r['writer']) != wc:
            continue
        e = rd[int(r['reader'])][o]
        e[0] += int(r['reads'])
        e[1] += int(r['reads_window'])
        e[2] = min(e[2], int(r['first_tick']))
        e[3] = max(e[3], int(r['last_tick']))
        e[4].add(r['detail'])
    print(f'\n## Item 1: board RAM outside the picture written by ${pc[:2].upper()}:{pc[2:].upper()}\n')
    total = collections.Counter()
    for r in mine.values():
        for k in r:
            if k not in ('offset', 'writer', 'reader_pcs', 'first_tick', 'last_tick'):
                total[k] += int(r[k])
    print(f"{len(mine):,} bytes, {total['writes']:,} writes ({total['writes_window']:,} in flight). Values: "
          f"{total['lives']:,}; never read {total['unread']:,} ({total['unread_window']:,} written in flight); "
          f"read by the same launch {total['same']:,} ({total['same_window']:,}); by a later launch of this PC "
          f"{total['same_pc']:,} ({total['same_pc_window']:,}); by other launch PCs {total['other_pc']:,} "
          f"({total['other_pc_window']:,}); by the CPU {total['cpu']:,} ({total['cpu_window']:,}); "
          f"by DMA {total['dma']:,} ({total['dma_window']:,}); by HDMA spans {total['span']:,} ({total['span_window']:,}).\n")
    print('| Range | bytes | writes (all / flight) | values never read | bytes read inside the writing launch / never read outside it | '
          'later launch of this PC: reads (all / flight) | other readers (all / flight) |')
    print('|---|---|---|---|---|---|---|')
    for a, b in runs(mine, 0x20):
        offs = [o for o in range(a, b + 1) if o in mine]
        rows = [mine[o] for o in offs]
        w = sum(int(r['writes']) for r in rows)
        ww = sum(int(r['writes_window']) for r in rows)
        un = sum(int(r['unread']) for r in rows)
        lv = sum(int(r['lives']) for r in rows)
        inside = sum(1 for r in rows if not any(int(r[k]) for k in ('same_pc', 'other_pc', 'cpu', 'dma', 'span')))
        same = sum(1 for r in rows if int(r['same']))
        sp = [rd[rc][o] for o in offs if o in rd[rc]]
        sp_text = f'{sum(e[0] for e in sp):,} / {sum(e[1] for e in sp):,} on {len(sp)} bytes' if sp else '-'
        others = []
        for c in sorted(rd):
            if c in (0, rc):
                continue
            hit = {o: rd[c][o] for o in offs if o in rd[c]}
            if not hit:
                continue
            n = sum(e[0] for e in hit.values())
            nw = sum(e[1] for e in hit.values())
            t0 = min(e[2] for e in hit.values())
            t1 = max(e[3] for e in hit.values())
            det = sorted(set().union(*(e[4] for e in hit.values())) - {'0'})
            who = rname(c) + (' at ' + ', '.join('$' + d[:2].upper() + ':' + d[2:].upper() for d in det) if c == 1 and det else '')
            who += f' (to ${det[0][-4:].upper()})' if c == 2 and det else ''
            others.append(f'{who}: {n:,} / {nw:,} on {len(hit)} bytes, ticks {t0}-{t1}')
        print(f"| ${a:04X}-${b:04X} | {len(offs)} | {w:,} / {ww:,} | {un:,} of {lv:,} | {same} / {inside} | {sp_text} | "
              f"{'; '.join(others) if others else '-'} |")
    print('\nBytes read by later launches of this PC in flight (by read tick):',
          fmt_runs([o for o, e in rd[rc].items() if e[1]], 1, 400))

    # Picture area: who reads what this PC wrote there.
    print(f'\n## Picture area (${PICTURE:04X}-$7FFF) written by this PC, by reader\n')
    pic = collections.defaultdict(lambda: [0, 0, set(), 1 << 30, 0, set()])
    for r in reads:
        o = int(r['offset'], 16)
        if int(r['writer']) != wc or o < PICTURE:
            continue
        e = pic[int(r['reader'])]
        e[0] += int(r['reads'])
        e[1] += int(r['reads_window'])
        e[2].add(o)
        e[3] = min(e[3], int(r['first_tick']))
        e[4] = max(e[4], int(r['last_tick']))
        e[5].add(r['detail'])
    for c, e in sorted(pic.items()):
        det = sorted(e[5] - {'0'})
        extra = ' at ' + ', '.join('$' + d[:2].upper() + ':' + d[2:].upper() for d in det) if c == 1 else \
            ' to $' + ', $'.join(d[-4:].upper() for d in det) if c == 2 else ''
        print(f'- {rname(c)}{extra}: {e[0]:,} reads ({e[1]:,} in flight) of {len(e[2]):,} bytes, ticks {e[3]}-{e[4]}')
    print('\nByte writers of the picture area:')
    pw = collections.defaultdict(lambda: [set(), 0, 0])
    for r in lives:
        o = int(r['offset'], 16)
        if o >= PICTURE:
            e = pw[int(r['writer'])]
            e[0].add(o)
            e[1] += int(r['writes'])
            e[2] += int(r['writes_window'])
    for c, e in sorted(pw.items()):
        print(f'- {wname(c)}: {e[1]:,} writes ({e[2]:,} in flight) to {fmt_runs(e[0])}')

    # Item 3: inputs. Bytes this PC reads that someone else wrote last.
    print(f'\n## Item 3: board RAM inputs of this PC, by last writer\n')
    inp = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0]))
    for r in reads:
        if int(r['reader']) != rc or int(r['writer']) == wc:
            continue
        e = inp[int(r['writer'])][int(r['offset'], 16)]
        e[0] += int(r['reads'])
        e[1] += int(r['reads_window'])
    for c, d in sorted(inp.items()):
        flight = [o for o, e in d.items() if e[1]]
        print(f'- {wname(c)}: {len(d):,} bytes, {sum(e[0] for e in d.values()):,} reads '
              f'({sum(e[1] for e in d.values()):,} in flight). All: {fmt_runs(d, 0x10, 12)}. '
              f"In flight: {fmt_runs(flight, 0x10, 12) if flight else 'none'}")

    # ROM ranges by bank, never contents.
    print('\n## ROM offsets latched by this PC (LoROM banks)\n')
    for scope in ('whole', 'window'):
        banks = collections.defaultdict(lambda: [0, []])
        for r in csv.DictReader(open(os.path.join(dir, 'rom.csv'))):
            if int(r['index']) != index or r['scope'] != scope:
                continue
            first, last = int(r['first'], 16), int(r['last'], 16)
            while first <= last:
                bank = first // 0x8000
                end = min(last, bank * 0x8000 + 0x7fff)
                banks[bank][0] += end - first + 1
                banks[bank][1].append((first, end))
                first = end + 1
        print(f"{'Whole replay' if scope == 'whole' else 'Flight'}:")
        for bank, (n, rr) in sorted(banks.items()):
            lo = min(a for a, _ in rr) % 0x8000 + 0x8000
            hi = max(b for _, b in rr) % 0x8000 + 0x8000
            print(f'- bank ${bank:02X}: {n:,} bytes in {len(rr)} runs within ${lo:04X}-${hi:04X}')

    # Item 2: CPU reads of registers this PC left changed, and inputs.
    print('\n## Item 2: CPU reads of $3000-$303F\n')
    regs = list(csv.DictReader(open(os.path.join(dir, 'register-reads.csv'))))
    agg = collections.defaultdict(lambda: [0, 0, 1 << 30, 0, set()])
    for r in regs:
        tag = int(r['tag'])
        who = wname(tag)
        key = (r['address'], r['width'], who, r['go'], r['cpu_pc'])
        e = agg[key]
        e[0] += int(r['reads'])
        e[1] += int(r['reads_window'])
        e[2] = min(e[2], int(r['first_tick']))
        e[3] = max(e[3], int(r['last_tick']))
        e[4].add(r['launch_bits'])
    print('| register | width | last changed by | GO at read | CPU PC | reads (all / flight) | ticks | bits changed by launches |')
    print('|---|---|---|---|---|---|---|---|')
    for k, e in sorted(agg.items(), key=lambda kv: (kv[0][0], kv[0][2] != wname(wc), kv[0][2], kv[0][3], kv[0][4])):
        if k[2] != wname(wc):
            continue
        print(f"| ${k[0].upper()} | {k[1]} | {k[2]} | {k[3]} | ${k[4][:2].upper()}:{k[4][2:].upper()} | "
              f"{e[0]:,} / {e[1]:,} | {e[2]}-{e[3]} | {','.join(sorted(e[4]))} |")
    addrs = sorted({r['address'] for r in regs})
    print('\nAll registers the CPU reads, any writer:', ', '.join('$' + a.upper() for a in addrs))
    pcs_seen = sorted({r['cpu_pc'] for r in regs})
    print('CPU PCs reading them:', ', '.join('$' + p[:2].upper() + ':' + p[2:].upper() for p in pcs_seen))
    rg = [r for r in csv.DictReader(open(os.path.join(dir, 'registers.csv')))]
    print('\nRegister bytes this PC leaves changed at STOP (count of STOPs):',
          ', '.join(f"${r['item'].upper()} {int(r['count']):,}" for r in rg
                    if int(r['index']) == index and r['kind'] == 'changed'))
    print('SFR bits this PC leaves changed at STOP:',
          ', '.join(f"bit {r['item']} {int(r['count']):,}" for r in rg
                    if int(r['index']) == index and r['kind'] == 'sfr_bit_changed'))
    written = collections.defaultdict(list)
    for r in rg:
        if r['kind'] == 'cpu_written_before':
            written[r['item']].append(int(r['index']))
    print('Register bytes the CPU writes before launches (any PC):',
          ', '.join(f'${k.upper()} before {len(v)} PCs' for k, v in sorted(written.items())))
    an = list(csv.DictReader(open(os.path.join(dir, 'anomalies.csv'))))
    print('\nAnomalies (whole / flight):', ', '.join(f"{r['name']} {r['whole']}/{r['window']}" for r in an))


if __name__ == '__main__':
    if len(sys.argv) == 8 and sys.argv[1] == 'compare':
        compare(*sys.argv[2:])
    elif len(sys.argv) in (3, 4) and sys.argv[1] == 'report':
        report(*sys.argv[2:])
    else:
        sys.exit(__doc__)
