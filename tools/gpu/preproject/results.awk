function fail(msg) {print "Invalid perspective report, " msg >"/dev/stderr";exit 1}
function ms(n) {return 1000*n/w[2]}
{for(i=1;i<=NF;i++) w[++n]=$i}
END {
    frames=w[3]
    if(!w[1] || w[5] || !w[2] || w[4]!=frames || n!=5+20*frames ||
       frames!=(trial=="smoke"?3:225))
        fail("completed " w[4] "/" frames " errors " w[5])
    print "tick,faces,triangles,vertices,exact,within_1,max_error,xy_send_ms,xy_idle_ms,xy_poly,xyz_send_ms,xyz_idle_ms,xyz_poly,covered,drawn,missing,extra,recolored,spilled" >csv
    prev=trial=="smoke"?0:4951
    for(i=1;i<=frames;i++){
        for(j=1;j<=20;j++){
            a[j]=w[5+20*(i-1)+j]
            sum[j]+=a[j]
        }
        if(a[1]<=prev || a[20] || a[4]<a[6] || a[6]<a[5] || a[8]>a[9] ||
           a[11]>a[12] || a[13]>a[3] || a[10]>a[3] ||
           a[14]-a[16]+a[17]!=a[15] || a[16]+a[18]>a[14] || a[14]+a[17]>224*192)
            fail("counters on picture " i)
        prev=a[1]
        maxerr=a[7]>maxerr?a[7]:maxerr
        for(j=i;j>1 && times[j-1]>a[11];j--) times[j]=times[j-1]
        times[j]=a[11]
        printf "%d",a[1] >csv
        for(j=2;j<=19;j++){
            if(j==8 || j==9 || j==11 || j==12) printf ",%.6f",ms(a[j]) >csv
            else printf ",%d",a[j] >csv
        }
        print "" >csv
    }
    if(trial=="flight" && prev!=5851) fail("missing end of flight")
    delta=sum[16]+sum[17]+sum[18]
    if(!sum[4] || !sum[14] || !sum[15] ||
        (trial=="smoke" && (delta || sum[19] || sum[5]!=sum[4] || sum[4]!=10 || a[14]!=0 || a[15]!=0)))
        fail("geometry or control mismatch, differing pixels " delta " points " sum[5] "/" sum[4])
    printf "%d pictures, %d faces, %d triangles, %d vertex inputs\n",frames,sum[2],sum[3],sum[4]
    printf "XY control %.4f ms submit, %.4f ms through idle per picture\n",ms(sum[8])/frames,ms(sum[9])/frames
    printf "XYZ camera %.4f ms submit, %.4f ms through idle per picture, p95 %.4f, max %.4f ms submit\n",ms(sum[11])/frames,ms(sum[12])/frames,ms(times[int((95*frames+99)/100)]),ms(times[frames])
    if(trial=="flight") printf "XYZ minus XY submission %.4f ms/tick for 900 guest ticks\n", ms(sum[11]-sum[8])/900
    printf "%d exact (%.2f%%), %d within one pixel (%.2f%%), max axis error %d px\n",sum[5],100*sum[5]/sum[4],sum[6],100*sum[6]/sum[4],maxerr
    printf "%d XY painted, %d XYZ painted, %d missing, %d extra, %d different index, %d outside layer\n",sum[14],sum[15],sum[16],sum[17],sum[18],sum[19]
    printf "%d pixels differ, %.3f%% of painted union, %.4f%% of whole surface\n",delta,100*delta/(sum[14]+sum[17]),100*delta/(frames*224*192)
}
