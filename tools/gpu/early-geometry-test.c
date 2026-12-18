#include "early-geometry.h"
#include <assert.h>
#include <limits.h>

int main(void) {
    EarlyObject obj={0};
    EarlyPoint input[]={{INT16_MAX,0,1},{-2,INT16_MIN,2},{4,5,3}};
    EarlyPoint offset={1,-1,1};
    uint8_t stream[]={8,0,1,2,0,1,2,1,0};
    const uint8_t order[]={0,1,2,0,1,2,1,0};
    EarlyFace out={0};
    assert(early_stage(&obj,3,input,3,offset,stream,sizeof stream));
    input[1].x=9;
    stream[2]=6;
    assert(early_confirm(&obj,3,true,1,order,8,7,&out));
    assert(out.n==8 && out.ink==7 && out.p[0].x==INT16_MIN);
    assert(out.p[1].y==INT16_MAX && out.p[1].x==-1 && out.p[7].z==2);

    unsigned char saved[sizeof out];
    memcpy(saved,&out,sizeof out);
    assert(!early_confirm(&obj,3,false,1,order,3,4,&out));
    assert(!early_confirm(&obj,3,true,UINT_MAX,order,3,4,&out));
    assert(!early_confirm(&obj,3,true,1,stream+1,3,4,&out));
    assert(!early_confirm(&obj,4,true,1,order,3,4,&out));
    assert(!early_confirm(&obj,3,true,2,order,8,4,&out));
    assert(!early_confirm(&obj,3,true,1,order,9,4,&out));
    assert(!early_confirm(&obj,3,true,1,order,2,4,&out));
    assert(early_stage(&obj,4,input,3,offset,stream,sizeof stream));
    assert(!early_confirm(&obj,4,true,1,stream+1,3,4,&out));
    input[2].z=-1;
    assert(early_stage(&obj,5,input,3,offset,order,sizeof order));
    assert(!early_confirm(&obj,5,true,0,order,3,4,&out));
    assert(!early_stage(&obj,6,input,EarlyPoints+1,offset,order,sizeof order));
    assert(!obj.token);
    assert(!early_stage(&obj,7,input,3,offset,order,EarlyIndices+1));
    assert(!early_confirm(&obj,0,true,0,order,3,4,&out));
    assert(memcmp(saved,&out,sizeof out)==0);
    return 0;
}
