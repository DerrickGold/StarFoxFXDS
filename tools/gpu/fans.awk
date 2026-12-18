# Read the little-endian g_probe dump via od on the development host.
# Fail closed on incomplete frames, stale swaps and implausible counters.
function fail(why) { print "Invalid GPU report, " why > "/dev/stderr"; exit 1 }
function ms(t) { return t*1000/w[2] }
{ for (i=1;i<=NF;i++) w[++n]=$i }
END {
    frames=225
    passes=10
    if (n!=6+passes*frames*16 || w[1]!=1 || !w[2] || w[3]!=frames || w[4]!=passes || w[5] || w[6]!=passes*frames)
        fail("length, status or hardware errors " w[5])
    print "pass,tick,primitives,submit_ms,idle_ms,vertices,polygons,covered,drawn,missing,extra,wrong,flat_diff,dither_diff,collapsed" > csv
    split("fans exact relaxed right tips",methods," ")
    for (p=0;p<passes;p++) {
        mode=methods[int(p/2)+1] "-" (p%2 ? "checker" : "flat")
        verts=(p<2 || p>=6 ? 3 : 4)
        prev=4951
        worst=max_t=tick=0
        for (i=1;i<=frames;i++) {
            id=p*frames+i
            b=6+16*(id-1)
            for (j=1;j<=16;j++) {
                a[j]=w[b+j]
                sum[p,j]+=a[j]
            }
            if (a[1]<=prev || a[1]>5851 || a[15]!=16+int(id/1024)+(id%1024)*32 || a[16] || a[3]>a[4] ||
                a[7]-a[9]+a[10]!=a[8] || a[9]+a[11]>a[7] || a[7]+a[10]>224*192 ||
                a[5]>verts*a[2] || a[6]>a[2])
                fail("counters at " id)
            if (p>=6 && a[2]!=w[6+16*(i-1)+2]) fail("triangle count changed at " id)
            if (p && (a[1]!=w[b+1-16*frames] || (p%2 && a[2]!=w[b+2-16*frames]) ||
                      a[7]!=w[b+7-16*frames] || a[13]!=w[b+13-16*frames]))
                fail("pass mismatch at " id)
            prev=a[1]
            errs=a[9]+a[10]+a[11]
            if (errs>worst) { worst=errs; tick=prev }
            if (a[3]>max_t) max_t=a[3]
            for (j=i;j>1 && ordered[j-1]>a[3];j--) ordered[j]=ordered[j-1]
            ordered[j]=a[3]
            printf "%s,%d,%d,%.6f,%.6f",mode,a[1],a[2],ms(a[3]),ms(a[4]) > csv
            for (j=5;j<=14;j++) printf ",%d",a[j] > csv
            print "" > csv
        }
        if (prev!=5851) fail("incomplete flight")
        delta=sum[p,9]+sum[p,10]+sum[p,11]
        if ((p==2 && sum[p,12]) || (p==3 && delta)) fail("strip control mismatch " sum[p,12] "/" delta)
        printf "%s, %d primitives over %d pictures, mean %.4f ms submit, %.4f through idle, %.4f ms/guest tick\n",mode,sum[p,2],frames,ms(sum[p,3])/frames,ms(sum[p,4])/frames,ms(sum[p,3])/900
        printf "  submit median %.4f, p95 %.4f, max %.4f ms\n",ms(ordered[113]),ms(ordered[214]),ms(max_t)
        printf "  %d painted, %d drawn, %d missing (%.2f%%), %d extra, %d different color\n",sum[p,7],sum[p,8],sum[p,9],100*sum[p,9]/sum[p,7],sum[p,10],sum[p,11]
        printf "  %d changed (%.2f%% of surface, %.2f%% of union), worst %d at tick %d\n",delta,100*delta/(frames*224*192),100*delta/(sum[p,7]+sum[p,10]),worst,tick
        printf "  %d vs flat, %d differ between references, %d match only flat\n",sum[p,12],sum[p,13],sum[p,14]
    }
}
