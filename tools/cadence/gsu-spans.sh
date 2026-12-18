# Sourced inside build/debug. Append the ARM9 call and three state watches.
test "${PROFILE:-0}" = 1 || { echo 'PROFILE_GSU requires PROFILE=1' >&2; exit 2; }
probe=$(sh ../../tools/cadence/gsu-probe.sh)
read -r step board pc_off starting_off sfr_off go <<EOF
$probe
EOF
set -- "$@" --profile-spans "$step" --span-watch "$((board+pc_off))" \
    --span-watch "$((board+starting_off))" --span-watch "$((board+sfr_off))"
