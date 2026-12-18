# The source vertex buffer is populated only by 'o'/'v', sampled before
# projection. The later 'i' and 'f' records supply topology and controls.
function fail(msg) {
    print "early-scene: event " NR ": " msg >"/dev/stderr"
    bad=1
    exit 1
}
function signed16(a) { return (a+98304)%65536-32768 }
function floorQ15(a) { return a<0 ? -int((32767-a)/32768) : int(a/32768) }
function verify(a,z,    scale,factor) {
    scale = z<=256 ? 16 : 1
    factor = int(32767*256/(2*int(z*scale/2)))
    return floorQ15(a*scale*factor)
}
BEGIN { raw=0; kept[0]=0; near=32768 }
pending && $1!="e" { fail("missing shadow packet") }
$1=="o" {
    if (nv!=n || NF!=8) fail("incomplete object")
    if (!objects++) { cx=$7; cy=$8 }
    if (cx!=$7 || cy!=$8) fail("camera changed")
    n=$3; dx=$4; dy=$5; dz=$6
    nv=ng=0
    next
}
$1=="v" {
    if (nv>=n || NF!=4) fail("vertex outside object")
    x[nv]=signed16($2+dx)
    y[nv]=signed16($3+dy)
    z[nv]=signed16($4+dz)
    nv++
    vertices++
    next
}
$1=="i" {
    if (nv!=n || $5<0 || $5>=n || $4!=1954 || NF!=8) fail("invalid vertex reference")
    if ($2==2434) { ng=0; remaining=$3; clip=0 }
    if (remaining!=$3) fail("non-sequential gather")
    remaining--
    addr[ng]=$2
    v[ng]=$5
    px[ng]=$6
    py[ng]=$7
    if ($8!=7936) clip=1
    ng++
    next
}
$1=="f" {
    if (ng==0 || remaining!=0 || NF!=4+2*$3) fail("incomplete face")
    tick[raw]=$2
    ink=$4
    if (!clip) {
        if (ng!=$3 || ng<3 || ng>8) fail("face order changed")
        for (j=0;j<ng;j++)
            if (addr[j]!=2434+4*j || px[j]!=$(5+j*2) || py[j]!=$(6+j*2)) fail("gather changed")
    }
    pending=1
    next
}
$1=="e" {
    if (!pending) fail("unexpected shadow packet")
    pending=0
    if (clip) {
        if (NF!=2 || $2!=0) fail("clipped face submitted")
        clipped++
    } else {
        if (ng!=$2 || ink!=$3 || NF!=3+3*ng) fail("shadow metadata")
        face=sprintf("{%d,%d,{",$2,$3)
        for (j=0;j<ng;j++) {
            i=v[j]
            a=4+3*j
            if ($a!=x[i] || $(a+1)!=y[i] || $(a+2)!=z[i]) fail("shadow position")
            if (z[i]<16 || z[i]>12288) fail("unsupported depth")
            if (cx+verify(x[i],z[i])!=px[j] || cy+verify(y[i],z[i])!=py[j]) fail("projection mismatch")
            if (px[j]<0 || px[j]>255 || py[j]<0 || py[j]>255) fail("invalid control position")
            if (z[i]<near) near=z[i]
            if (z[i]>far) far=z[i]
            face=face sprintf("{%d,%d,%d,%d,%d},",$a,$(a+1),$(a+2),px[j],py[j])
        }
        corners+=ng
        faces[nf++]=face "}},"
    }
    kept[++raw]=nf+0
    ng=0
    next
}
$1=="p" {
    if ($3!=last || $3+$4>raw || NF!=4) fail("packet range")
    for (i=$3;i<$3+$4;i++)
        if (tick[i]<=endTick || tick[i]>$2) fail("tick outside packet")
    last=$3+$4
    endTick=$2
    packets[np++]=sprintf("{%d,%d,%d},",$2,kept[$3],kept[last]-kept[$3])
    next
}
$1 ~ /^[abcds]$/ { next }
{ fail("unknown event") }
END {
    if (bad) exit 1
    if (pending || last!=raw || nv!=n || !np || !nf || nf>65535) fail("invalid capture")
    printf "enum { frame_count=%d, face_count=%d, center_x=%d, center_y=%d, focal=256 };\n",np,nf,cx,cy
    print "static const Packet packets[frame_count]={"
    for (i=0;i<np;i++) print packets[i]
    print "};\nstatic const Face faces[face_count]={"
    for (i=0;i<nf;i++) print faces[i]
    print "};"
    printf "%d pictures, %d objects, %d input points, %d/%d faces, %d clipped, %d checked vertices, depth %d..%d\n",np,objects,vertices,nf,raw,clipped,corners,near,far >"/dev/stderr"
}
