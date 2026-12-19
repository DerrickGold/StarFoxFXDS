# Complete and incomplete launches of $01:AC1D per scene of a host route.
#   awk -f tools/gpu3d/scenes.awk build/host/corneria.log build/gpu3d/launches.csv
#   awk -f tools/gpu3d/scenes.awk build/host/campaign.log build/gpu3d/launches.csv
# The first file is the route's host log (tools/host/corneria.sh or
# campaign.sh), the second the per-launch file SF_GPU3D_LOG of the same run
# (port/gpu3d_run.h, host builds only). Scenes follow the route's presses;
# after the last one, mode 1 is the launch cutscene and mode 2 the level.
# The map and the briefing (mode 3) run no $01:AC1D: launches after the
# press that leaves the controls screen are its fade-out ("controls out").
BEGIN { FS = "[ ,:]+" }
FNR == 1 { file++ }
file == 1 && /^Corneria Start / {
    route = "Corneria flight"
    press[++presses] = $7
    next
}
file == 1 && /^Route step / {
    route = "campaign"
    press[++presses] = $7
    next
}
file == 1 { next }
FNR == 1 {
    if (route == "Corneria flight")
        n = split("opening,title,controls,controls,training,controls,controls out,intro,flight", name, ",")
    else
        n = split("opening,title,controls,controls,controls,controls,controls out,intro,flight", name, ",")
    if (route == "campaign") { name[6] = "controls out"; name[7] = "intro"; name[8] = "flight" }
    next
}
{
    tick = $2 + 0
    k = 0
    while (k < presses && press[k + 1] <= tick) k++
    scene = name[k + 1]
    if (scene == "flight") scene = $3 == 1 ? "launch" : $3 == 2 ? "level 1" : "flight mode " $3
    if (!(scene in launches)) order[++scenes] = scene
    launches[scene]++
    if ($4 == 1) native[scene]++
    else {
        incomplete[scene]++
        why[scene, $5]++
        if (!((scene, $5) in seen)) { seen[scene, $5] = 1; reasons[scene] = reasons[scene] " " $5 }
    }
    total++; if ($4 == 1) totalNative++
}
END {
    printf "%s route: %d launches, %d complete, %d incomplete\n", route, total, totalNative, total - totalNative
    printf "%-12s %8s %8s %10s  %s\n", "scene", "launches", "complete", "incomplete", "fail bits (count)"
    for (i = 1; i <= scenes; i++) {
        s = order[i]
        line = ""
        m = split(reasons[s], r, " ")
        for (j = 1; j <= m; j++) line = line sprintf(" %s(%d)", r[j], why[s, r[j]])
        printf "%-12s %8d %8d %10d %s\n", s, launches[s], native[s], incomplete[s], line
    }
}
