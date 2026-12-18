# Compare two host tick logs (tools/host/corneria.sh) on the guest fields
# only: CPU, schedule, Super FX instruction count, display mode and CGRAM.
# The picture fields (vram, pixels, gsuram, queue) and the Super FX PC,
# registers and flags of a launch the native renderer replaced differ.
#   awk -f tools/gpu3d/compare-host.awk base.log gpu3d.log
function fields(line, out,    i, kv, n, f) {
    n = split(line, f, " ")
    for (i = 1; i <= n; i++) {
        split(f[i], kv, "=")
        out[kv[1]] = kv[2]
    }
}
FNR == 1 { file++ }
!/^tick=/ { next }
file == 1 { base[++nb] = $0; next }
{
    ++nn
    if (nn > nb) { extra++; next }
    split("", a); split("", b)
    fields(base[nn], a); fields($0, b)
    bad = ""
    split("tick pc phase irq done ready frame buffers ins display mode cgram", keys, " ")
    for (k = 1; k in keys; k++) if (a[keys[k]] != b[keys[k]]) bad = bad " " keys[k]
    if (bad != "") {
        if (!mismatches++) print "first guest mismatch at " a["tick"] ":" bad
    } else matched++
    if (a["pixels"] != b["pixels"]) pictures++
}
END {
    printf "%d ticks, %d with matching guest fields, %d mismatches, %d differing picture hashes\n",
        nn, matched, mismatches, pictures
    if (nn != nb || extra) { print "tick count differs: " nb " vs " nn; exit 1 }
    exit mismatches ? 1 : 0
}
