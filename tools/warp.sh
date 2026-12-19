#!/bin/sh
# Copy a debug cartridge (make debug) that starts the campaign at a later
# stage. Pick the route and launch on the map as usual: stage 1 ends after
# one second and the map moves on to the wanted stage.
# STAGE "continue" ends stage 1 as a game over and opens the Continue screen.
# Usage: sh tools/warp.sh STAGE [ROUTE 0-2, or - to choose on the map] [shield] IN.nds OUT.nds
set -eu
[ $# -ge 3 ] || { sed -n '2,7p' "$0" >&2; exit 2; }
python3 -I - "$@" <<'P'
import sys
*opts, src, dst = sys.argv[1:]
stage = 255 if opts[0] == 'continue' else int(opts[0])
route = 255 if len(opts) < 2 or opts[1] == '-' else int(opts[1])
assert (1 <= stage <= 7 or stage == 255) and route in (0, 1, 2, 255), 'stage 1 to 7, route 0 to 2'
d = bytearray(open(src, 'rb').read())
assert d.count(b'SFWARP1\0') == 1, 'not a debug cartridge with port/warp.h'
i = d.index(b'SFWARP1\0')
d[i + 8:i + 11] = bytes((stage, route, 'shield' in opts))
open(dst, 'wb').write(d)
P
