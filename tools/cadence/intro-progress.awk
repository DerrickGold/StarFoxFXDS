# awk [-v windowOnly=1] -f tools/cadence/intro-progress.awk boot.csv intro.log [guest.csv]
# The reference and host observe different raster positions. Match landmarks
# by game state, then compare the first phase 06 of each completed frame.
# The final opening landmark is at phase 04, before its phase 06. Never
# extrapolate that frame's completion or use host wall time as DS time.
BEGIN {
    if (ARGC < 3 || ARGC > 4) fail("expected reference CSV, host log and optional melonDS guest CSV")
    anchor(197,  2, 13,  "d21bccca", "de224e34")
    anchor(1246, 2, 277, "ee4dfdf7", "61c6d525")
    anchor(1958, 2, 421, "154d5892", "61c6d525")
    anchor(2076, 1, 15,  "aabc39f4", "acc0718e")
    anchor(2200, 1, 56,  "1ab56529", "acc0718e")
}
function fail(msg) {
    print "intro-progress: " msg > "/dev/stderr"
    aborted = 1
    exit 1
}
function anchor(t,m,f,v,c) {
    landmark[++marks] = t
    matchKey[t] = m "/" f "/" v "/" c
    original[matchKey[t]] = t
}
function decimal(x) {
    if (x !~ /^[0-9]+$/) fail("bad counter in " FILENAME " at line " FNR)
    return x+0
}
function hex(x,n,    v,i) {
    if (length(x) != n || x !~ /^[[:xdigit:]]+$/) fail("bad hex in " FILENAME " at line " FNR)
    for (i=1; i<=n; i++) v=v*16+index("0123456789abcdef",tolower(substr(x,i,1)))-1
    return v
}
function crc(x) { hex(x,8); return tolower(x) }
function sample(s,t,m,f,p,v,c,b,img,    key,r) {
    mode[s,t]=m; frame[s,t]=f; phase[s,t]=p
    # Prefix hashes to prevent awk treating digits and E as floating point.
    vram[s,t]="v" v; palette[s,t]="c" c; page[s,t]=b; pixel[s,t]="i" img
    key=m "/" f "/" v "/" c
    if (!s && (t in matchKey) && key != matchKey[t]) fail("wrong reference landmark " t)
    if (!s || !(key in original)) return
    r=original[key]
    if (r in at) {
        if (t != held[r]+1) fail("ambiguous landmark " r)
    } else {
        if (r != landmark[++found] || b != page[0,r]) fail("wrong landmark order or page at host tick " t)
        at[r]=t
    }
    held[r]=t
}
FILENAME == ARGV[1] {
    n=split($0,a,",")
    if (FNR==1) {
        width=n
        for (i=1;i<=n;i++) col[a[i]]=i
        split("tick start gameframe phase_00 word_004a word_004c video_crc32 vram_crc32 cgram_crc32 bgmode",names," ")
        for (i in names) if (!(names[i] in col)) fail("missing reference column " names[i])
        next
    }
    t=decimal(a[col["tick"]])
    if (n!=width || t!=FNR-1 || decimal(a[col["start"]])) fail("bad no-input reference at tick " t)
    if (t>2200) next
    b=tolower(a[col["word_004a"]] "/" a[col["word_004c"]])
    sample(0,t,hex(a[col["bgmode"]],2)%8,decimal(a[col["gameframe"]]),decimal(a[col["phase_00"]]),
           crc(a[col["vram_crc32"]]),crc(a[col["cgram_crc32"]]),b,crc(a[col["video_crc32"]]))
    next
}
FILENAME == ARGV[2] {
    if (!((0,2200) in frame)) fail("short reference")
    if ($1 != "tick=" FNR) fail("missing or invalid host tick " FNR)
    split("",field," ")
    for (i=2;i<=NF;i++) {
        split($i,a,"=")
        field[a[1]]=a[2]
    }
    if (watches) {
        split(field["buffers"],words,"/")
        pair[FNR]=hex(words[1],4)+65536*hex(words[2],4)
        steps[FNR]=decimal(field["ins"])%4294967296
    }
    sample(1,FNR,decimal(field["mode"]),hex(field["frame"],4),hex(field["phase"],2),
           crc(field["vram"]),crc(field["cgram"]),tolower(field["buffers"]),crc(field["pixels"]))
    next
}
FNR==1 {
    if ($0 !~ /^boundary,display_frame,counter,arm9_timestamp,/) fail("expected melonDS --guest-csv")
    FS=","
    next
}
{
    t=FNR-2
    if (decimal($1)!=t || decimal($3)!=t || decimal($2)<display || (t && decimal($4)<=stamp[t-1]))
        fail("invalid guest boundary " t)
    display=decimal($2)
    stamp[t]=decimal($4)
    if (watches && t<=at[2200]) {
        if (NF!=16 || decimal($14) || decimal($15)) fail("missing watches or fault at " t)
        if (t && (decimal($11)%256 != phase[1,t] || decimal($12)%65536 != frame[1,t] ||
            decimal($13) != pair[t] || decimal($16) != steps[t]))
            fail("host and ARM9 disagree at boundary " t)
    }
}
function event(s,key,t,val,   j) {
    j=++count[s,key]
    value[s,key,j]=val
    if (j>1) interval[s,key,j]=t-last[s,key]
    last[s,key]=t
}
function scan(s,start,stop,m,    t,f) {
    for (t=start;t<=stop;t++) {
        f=frame[s,t]
        if (mode[s,t]!=m || (t>start && f!=frame[s,t-1] && f!=frame[s,t-1]+1))
            fail("broken " (s?"host":"reference") " progression at tick " t)
        if (t==start || f!=frame[s,t-1]) event(s,"GAMEFRAME",t,f)
        if (t==start || vram[s,t]!=vram[s,t-1]) event(s,"VRAM",t,vram[s,t])
        if (t==start || palette[s,t]!=palette[s,t-1]) event(s,"CGRAM",t,palette[s,t])
        if (t==start || page[s,t]!=page[s,t-1]) event(s,"Pages",t,page[s,t])
        if (t==start || pixel[s,t]!=pixel[s,t-1]) pictures[s]++
        if (phase[s,t]!=6 || seen[s,f]) continue
        seen[s,f]=1
        event(s,"Phase06",t,f "/" vram[s,t] "/" palette[s,t] "/" page[s,t])
        if (pixel[s,t]!=previous[s]) stable[s]++
        previous[s]=pixel[s,t]
    }
}
function compare(key,    j,hits,steps,n) {
    n=count[0,key]
    for (j=1;j<=n;j++) {
        if ("x" value[0,key,j]=="x" value[1,key,j]) hits++
        if (j>1 && interval[0,key,j]==interval[1,key,j]) steps++
    }
    printf "  %-10s ordered %d/%d (%d host), intervals %d/%d\n",key,hits,n,count[1,key],steps,n-1
    if (hits!=n || count[1,key]!=n || steps!=n-1 || last[0,key]-base!=last[1,key]-at[base]) bad=1
}
function window(label,r,q,   a,b) {
    split("",count); split("",value); split("",interval); split("",last)
    split("",seen); split("",stable); split("",previous); split("",pictures)
    a=at[r]; b=at[q]; base=r
    scan(0,r,q,mode[0,r])
    scan(1,a,b,mode[0,r])
    if (windowOnly) return
    if (q-r != b-a) bad=1
    printf "%s SNES %d..%d, host %d..%d, picture changes %d/%d, stable changes %d/%d (host/reference)\n", \
        label,r,q,a,b,pictures[1]-1,pictures[0]-1,stable[1]-1,stable[0]-1
    # The video CRC and host pixel hash cover different renderers. Only
    # compare changes; VRAM, CGRAM and the page pair are directly comparable.
    if (pictures[0]!=pictures[1] || stable[0]!=stable[1] || stable[1]!=count[1,"Phase06"]) bad=1
    compare("GAMEFRAME"); compare("Phase06"); compare("VRAM"); compare("CGRAM"); compare("Pages")
}
function timing(label,r,q,    a,b,ref,elapsed) {
    a=at[r]; b=at[q]
    if (!(a in stamp) || !(b in stamp)) fail("guest CSV missing boundary " a " or " b)
    ref=(q-r)/60.098811862
    elapsed=(stamp[b]-stamp[a])/67027964
    printf "%-8s SNES %.3f s, DS %.3f s, %.3f ms/tick, %.2f%%\n",label,ref,elapsed,1000*elapsed/(b-a),100*ref/elapsed
}
END {
    if (aborted) exit 1
    if (found!=marks) fail("missing host landmark for reference tick " landmark[found+1])
    window("Opening",197,1958)
    window("Flyover",1246,1958)
    window("Title",2076,2200)
    if (windowOnly) {
        print at[197],at[1246],at[1958],at[2076],at[2200]
        exit 0
    }
    if (ARGC==4) {
        if (bad) print "Unverified timing only. Reference checks failed."
        timing("Opening",197,1958)
        timing("Flyover",1246,1958)
        timing("Title",2076,2200)
        timing("Opening through title",197,2200)
        if(0 in stamp)
            printf "Excluded before opening, guest tick 0..%d (including audio loading) %.3f s\n",at[197],(stamp[at[197]]-stamp[0])/67027964
    }
    if (bad) exit 1
}
