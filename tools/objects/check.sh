#!/bin/sh
# Compare port/objects.h and port/contact.h with the translated code on the
# host: every pass they would take natively in all 19 stages
# (tools/host/tour.sh), except those with an interrupt inside. Run after an
# OBJECTS=1 make debug or make regen. Writes build/host/tour/*.csv.
# Usage: sh tools/objects/check.sh [ticks per stage, default 9000] [jobs]
set -eu
cd "$(dirname "$0")/../.."
grep -q '^#define SF_OBJECTS 1$' build/gen/sf_draw.h || { echo 'Generate with OBJECTS=1 first.' >&2; exit 1; }
TOUR_OBJECTS=1 sh tools/host/tour.sh "$@"
awk '/^objects check:/ && / times$/ { n = $(NF - 1); sub(/^objects check: /, ""); sub(/ [0-9]+ times$/, ""); t[$0] += n; next }
     /^objects check:/ && /not compared/ { s += $3 } END { for (k in t) print k, t[k], "times"; print "not compared:", s + 0 }' \
    build/host/tour/*.log
