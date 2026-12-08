/* SPDX-License-Identifier: MIT */
#include "escapade/escapade_chx_atlas.h"
#include "../../src/owner_box.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
typedef struct {uint8_t pixels[32];unsigned calls;bool fail,bad;} source;
static bool provider(void *ctx,const char *s,size_t n,uint8_t cols,uint16_t flags,esc_chx_mask *out){
    source *p=ctx;++p->calls;if(p->fail)return false;
    if(n==1&&*s==' '){*out=(esc_chx_mask){0};return true;}
    for(unsigned i=0;i<32;++i)p->pixels[i]=(uint8_t)((unsigned)(uint8_t)s[0]+i+flags);
    *out=(esc_chx_mask){p->pixels,cols*3u,4,8,p->bad?1u:32u};return true;
}
static int compose(void){
    uint8_t src[16]={0,64,128,255,255,128,64,0,0,0,0,0,0,0,0,0},dst[16];
    esc_text_instance g[2]={{0}};g[0].glyph_w=2;g[0].glyph_h=2;g[0].atlas_w=2;g[0].atlas_h=2;
    g[0].bearing_x=1;g[0].bearing_y=1;g[1]=g[0];g[1].atlas_x=2;
    CHECK(esc_owner_compose(dst,4,4,src,4,4,g,2));
    CHECK(dst[5]==128&&dst[6]==255&&dst[9]==255&&dst[10]==128&&dst[0]==0&&dst[15]==0);
    g[0].bearing_x=-1;g[0].bearing_y=-1;
    CHECK(esc_owner_compose(dst,4,4,src,4,4,g,1));CHECK(dst[0]==128&&dst[1]==0);
    g[0].atlas_x=NAN;CHECK(!esc_owner_compose(dst,4,4,src,4,4,g,1));CHECK(dst[0]==128);
    return 0;
}
int main(void){
    source p={0};esc_chx_atlas_config c={64,64,3,4,64,8,provider,&p};
    esc_chx_atlas *a=esc_chx_atlas_create(&c);CHECK(a);esc_chx_atlas_view v;
    CHECK(esc_chx_atlas_peek(a,&v)&&v.row_count==64&&v.generation==1);esc_chx_atlas_ack(a);
    esc_chx_atlas_ref r,q;CHECK(esc_chx_atlas_lookup(a,"A",1,1,0,&r));
    CHECK(esc_chx_atlas_lookup(a,"A",1,1,ESC_ATTR_DIM|ESC_ATTR_REVERSE,&q));CHECK(!memcmp(&r,&q,sizeof r)&&p.calls==1);
    CHECK(esc_chx_atlas_lookup(a,"A",1,1,ESC_ATTR_BOLD,&q));CHECK(memcmp(&r,&q,sizeof r)&&p.calls==2);
    CHECK(esc_chx_atlas_lookup(a,"A",1,2,0,&q)&&q.w==6&&q.h==4);
    esc_chx_mask m;CHECK(esc_chx_atlas_mask(a,"A",1,1,0,&m)&&m.data[0]=='A'&&m.data[m.stride]=='A'+8);
    CHECK(esc_chx_atlas_peek(a,&v)&&v.first_row==1&&v.row_count==4);CHECK(v.pixels[0]==0);esc_chx_atlas_ack(a);
    p.fail=true;q=r;CHECK(!esc_chx_atlas_lookup(a,"B",1,1,0,&q)&&!memcmp(&q,&r,sizeof q));p.fail=false;
    p.bad=true;CHECK(!esc_chx_atlas_lookup(a,"B",1,1,0,&q));p.bad=false;
    CHECK(esc_chx_atlas_peek(a,&v)&&v.row_count==0);
    CHECK(esc_chx_atlas_lookup(a," ",1,1,0,&q)&&q.w==0&&q.h==0);CHECK(esc_chx_atlas_mask(a," ",1,1,0,&m)&&!m.data);
    for(unsigned i=0;i<60;++i){char key[2]={'X',(char)i};CHECK(esc_chx_atlas_lookup(a,key,2,1,0,&q));}
    CHECK(!esc_chx_atlas_lookup(a,"overflow",8,1,0,&q));
    esc_chx_atlas_stats stats;CHECK(esc_chx_atlas_get_stats(a,&stats)&&stats.entries==64&&stats.hits>=3);
    CHECK(esc_chx_atlas_reset(a)&&esc_chx_atlas_generation(a)==2);
    CHECK(esc_chx_atlas_peek(a,&v)&&v.row_count==64&&v.pixels[(size_t)r.y*64+r.x]==0);
    CHECK(esc_chx_atlas_lookup(a,"A",1,1,0,&q)&&!memcmp(&q,&r,sizeof r));
    esc_chx_atlas_destroy(a);
    c.width=5;c.height=6;c.entries=8;a=esc_chx_atlas_create(&c);CHECK(a);
    CHECK(esc_chx_atlas_lookup(a,"A",1,1,0,&q));CHECK(!esc_chx_atlas_lookup(a,"B",1,1,0,&r));
    CHECK(esc_chx_atlas_lookup(a,"A",1,1,0,&r)&&!memcmp(&q,&r,sizeof r));esc_chx_atlas_destroy(a);
    CHECK(!compose());puts("owner atlas and coverage composition: passed");return 0;
}
