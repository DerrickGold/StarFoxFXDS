#!/bin/sh
# Host-only sensitivity probe, never a speed test or a replacement renderer.
# Requires the clocked build and host Corneria objects and log. The normal
# run must match every tick before comparing any suppressed pixels.
# SF_EXTENDED_LOG=1 uses the long replay. SF_KEEP_BOTTOM=32 tests keeping
# four bottom tile rows in addition to the left tile column. A match on
# this input cannot establish a safe band for rendering.
set -eu
cd "$(dirname "$0")/../.."
ref=build/host/corneria.log
if [ "${SF_EXTENDED_LOG:-0}" = 1 ]; then ref=build/host/corneria-extended.log; fi
if [ ! -s "$ref" ] || ! grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then
    echo 'First run the clocked build and host Corneria check.' >&2
    exit 1
fi
window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
ticks=$(grep -c '^tick=' "$ref")
bottom=${SF_KEEP_BOTTOM:-0}
case "$bottom" in ''|*[!0-9]*) echo 'Invalid SF_KEEP_BOTTOM' >&2; exit 2 ;; esac
[ "$bottom" -lt 192 ] || { echo 'SF_KEEP_BOTTOM must be below 192' >&2; exit 2; }
mkdir -p build/gpu
d=$(mktemp -d build/gpu/dependencies.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
build/tools/v2regen gsu --rom "${ROM:-sf.sfc}" --hook 01:a681 --hook 01:a75c --out "$d/marked.c"
make -s -f tools/host/core.mk -f - D="$d" dependencies <<'MAKE'
.PHONY: dependencies
dependencies:
	$(CC) $(FLAGS) -c tools/gpu/dependencies.c -o $(D)/probe.o
	$(CC) $(FLAGS) -Dsr_gsu_plot=dependency_plot -Dsr_gsu_rpix=dependency_rpix -c $(D)/marked.c -o $(D)/marked.o
	$(CXX) $(RUNTIME) $(OUT)/port/game.o $(D)/probe.o $(D)/marked.o $(GUEST) -lz -o $(D)/probe
MAKE
run() {
    SF_TICKS=$ticks SF_INTERVAL=1 SF_CAPTURE=0 SF_START=0 SF_SCENE_HEADER=/dev/null \
        SF_AFTER=${window% *} SF_THROUGH=${window#* } SF_KEEP_X=$1 SF_KEEP_BOTTOM=$bottom \
        "$d/probe" >"$d/$1" 2>&1 || { tail -10 "$d/$1" >&2; exit 1; }
}
run 224
grep -Ev '^(state |runs |read |Peak )| pictures, .* faces \(' "$d/224" >"$d/control"
cmp "$ref" "$d/control"
echo "Control matched $ticks host ticks. Suppress marked runs in (${window% *}, ${window#* }], inspect through $ticks."
for keep in 0 8; do
    if [ "$bottom" -gt 0 ] && [ "$keep" -eq 0 ]; then continue; fi
    run "$keep"
    awk -v keep="$keep" -v bottom="$bottom" -v first="${window% *}" -v last="${window#* }" -v ticks="$ticks" '
    FNR==1 { control=(NR==1) }
    $1=="runs" {
        if (control) geometry=$2 FS $3 FS $4 FS $5 FS $6
        else {
            printf "Keep %d left columns and %d bottom rows: suppressed %d/%d inked PLOT, geometry %s\n", keep,bottom,$7,$6,
                (geometry==($2 FS $3 FS $4 FS $5 FS $6) ? "identical" : "changed")
            seen++
        }
    }
    $1=="read" {
        key=$2 SUBSEP $3
        where=$4 FS $5 FS $6 FS $7 FS $8
        if (control) {
            addr[key]=where; value[key]=$9; total++
            if ($2>first && $2<=last) window++
        } else {
            if (!(key in addr)) extra++
            else if (addr[key]!=where) moved++
            else if ("v" value[key]!="v" $9) {
                if (diff++<3) printf "  tick %d read %d (%d,%d): %s -> %s\n",$2,$3,$4,$5,value[key],$9
                xy[$4 "," $5]++
                if ($2>last) later++
            }
            delete addr[key]
        }
    }
    $1=="state" || /^tick=/ {
        start=($1=="state" ? 2 : 1)
        t=substr($start,6)
        if (!control) samples[start]++
        for (i=start+1;i<=NF;i++) {
            split($i,p,"="); name=p[1]; key=t SUBSEP name
            if (control) original[key]=$i
            else if (original[key]!=$i) {
                if (!changed[name]++) begin[name]=t
                end[name]=t
                if (name !~ /^(queue|pixels|gsuram|vram)$/) nonvisual[t]=1
            }
        }
    }
    END {
        if (!total || !window || seen!=1 || samples[1]!=ticks || samples[2]!=ticks) exit 1
        for (key in addr) missing++
        for (key in nonvisual) count++
        printf "  RPIX %d total, %d in window, %d value differences (%d later), %d moved, %d missing, %d extra\n",
            total,window,diff,later,moved,missing,extra
        for (key in xy) printf "  RPIX differences at (%s): %d\n",key,xy[key]
        printf "  Nonvisual tick differences incl. CPU, WRAM, GSU registers and $0000..2BFF: %d/%d\n",count,ticks
        for (key in changed) printf "  %-10s %d changed ticks, first %d last %d\n",key,changed[key],begin[key],end[key]
    }' "$d/224" "$d/$keep"
done
