# Validate the final sparse registry, independent of the discovery report.
# The two manual inventories are read *after* generation, never as input to it.
/^# BEGIN manual discovery roots$/ { manual = 1; next }
/^# END manual discovery roots$/ { manual = 0; next }
/^bank = / { bank = toupper($3); next }
/^## bank[[:xdigit:]][[:xdigit:]]\.cfg / {
    bank = toupper(substr($2, 5, 2))
    extra = 1
    next
}
$1 == "func" && (manual || extra) {
    if ($4 != "entry_mx:1,0") {
        print "Unexpected width in callback inventory at " FILENAME ":" FNR >"/dev/stderr"
        bad = 1
    }
    pc = bank toupper($3)
    group = extra ? "supplemental" : ($2 ~ /^Command/ ? "command" : "callback")
    required[pc] = group
    count[group]++
    next
}
# M1/X0 is bit 2 of the mask. Match it as a hex digit for POSIX awk.
$1 == "{" && $2 ~ /^0x[[:xdigit:]]+u,$/ && $3 ~ /^0x[4567CcDdEeFf]u,$/ {
    installed[toupper(substr($2, 3, 6))] = 1
}
END {
    if (count["command"] != 167 || count["callback"] != 52 || count["supplemental"] != 557) {
        print "Unexpected callback inventory. Check the marked blocks and supplemental list." >"/dev/stderr"
        bad = 1
    }
    for (pc in required) {
        if (!(pc in installed)) {
            print "Missing M1/X0 " required[pc] " " pc >"/dev/stderr"
            bad = 1
        }
    }
    if (bad) exit 1
    print "Verified M1/X0 dispatch for 167 commands, 52 callbacks and 557 supplemental roots"
}
