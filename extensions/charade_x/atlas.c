/* SPDX-License-Identifier: MIT */
#include "escapade/escapade_chx_atlas.h"
#include <stdlib.h>
#include <string.h>
typedef struct {
    uint64_t hash;
    esc_chx_atlas_ref ref;
    uint16_t flags;
    uint8_t len,columns;
} atlas_entry;
struct esc_chx_atlas {
    esc_chx_atlas_config cfg;
    uint8_t *pixels,*keys;
    atlas_entry *entries;
    uint32_t *slots;
    uint32_t slot_count,used,x,y,shelf,first,last;
    uint64_t generation,hits,misses,probes;
};
static uint64_t hash_key(const char *s,size_t n,uint8_t cols,uint16_t flags) {
    uint64_t h=UINT64_C(14695981039346656037);
    h=(h^cols)*UINT64_C(1099511628211);
    h=(h^flags)*UINT64_C(1099511628211);
    for(size_t i=0;i<n;++i) h=(h^(uint8_t)s[i])*UINT64_C(1099511628211);
    return h;
}
esc_chx_atlas *esc_chx_atlas_create(const esc_chx_atlas_config *c) {
    if(!c||!c->source||!c->entries||c->entries>65536u||!c->max_key_bytes||
       !c->cell_w||!c->cell_h||c->cell_w>256u||c->cell_h>256u||
       c->width>4096u||c->height>4096u||c->width<c->cell_w+2u||c->height<c->cell_h+2u)return NULL;
    esc_chx_atlas *a=calloc(1,sizeof *a);if(!a)return NULL;
    a->cfg=*c;a->slot_count=1;
    while(a->slot_count<2u*c->entries)a->slot_count*=2u;
    a->pixels=calloc(c->width,c->height);
    a->keys=malloc((size_t)c->entries*c->max_key_bytes);
    a->entries=calloc(c->entries,sizeof *a->entries);
    a->slots=calloc(a->slot_count,sizeof *a->slots);
    if(!a->pixels||!a->keys||!a->entries||!a->slots){esc_chx_atlas_destroy(a);return NULL;}
    a->generation=1;a->last=c->height;return a;
}
void esc_chx_atlas_destroy(esc_chx_atlas *a){if(a){free(a->pixels);free(a->keys);free(a->entries);free(a->slots);free(a);}}
bool esc_chx_atlas_reset(esc_chx_atlas *a){
    if(!a||a->generation==UINT64_MAX)return false;
    memset(a->pixels,0,(size_t)a->cfg.width*a->cfg.height);
    memset(a->slots,0,(size_t)a->slot_count*sizeof *a->slots);
    a->used=a->x=a->y=a->shelf=a->first=0;a->last=a->cfg.height;++a->generation;return true;
}
uint64_t esc_chx_atlas_generation(const esc_chx_atlas *a){return a?a->generation:0;}
bool esc_chx_atlas_lookup(void *ctx,const char *text,size_t len,uint8_t columns,uint16_t flags,esc_chx_atlas_ref *out){
    esc_chx_atlas *a=ctx;
    if(!a||!text||!len||len>a->cfg.max_key_bytes||!out||(columns!=1&&columns!=2))return false;
    flags&=ESC_ATTR_BOLD|ESC_ATTR_ITALIC;
    uint64_t h=hash_key(text,len,columns,flags);
    uint32_t slot=(uint32_t)h&(a->slot_count-1u);
    while(a->slots[slot]){
        ++a->probes;
        uint32_t id=a->slots[slot]-1u;const atlas_entry *e=a->entries+id;
        if(e->hash==h&&e->len==len&&e->columns==columns&&e->flags==flags&&
           !memcmp(a->keys+(size_t)id*a->cfg.max_key_bytes,text,len)){
            ++a->hits;*out=e->ref;return true;
        }
        slot=(slot+1u)&(a->slot_count-1u);
    }
    ++a->probes;++a->misses;
    if(a->used==a->cfg.entries)return false;
    esc_chx_mask m={0};
    if(!a->cfg.source(a->cfg.ctx,text,len,columns,flags,&m))return false;
    esc_chx_atlas_ref ref={0};uint32_t x=a->x,y=a->y,shelf=a->shelf;
    if(m.data||m.w||m.h||m.stride||m.cap){
        if(!m.data||m.w!=(uint32_t)a->cfg.cell_w*columns||m.h!=a->cfg.cell_h||m.stride<m.w||
           m.cap<m.w||(size_t)(m.h-1u)>(m.cap-m.w)/m.stride)return false;
        if(m.w+2u>a->cfg.width||m.h+2u>a->cfg.height)return false;
        if(x+m.w+2u>a->cfg.width){x=0;y+=shelf;shelf=0;}
        if(y+m.h+2u>a->cfg.height)return false;
        ref=(esc_chx_atlas_ref){x+1u,y+1u,m.w,m.h};
        /* Source masks must not overlap atlas storage. Padding is zero from reset. */
        for(uint32_t r=0;r<m.h;++r)memcpy(a->pixels+(size_t)(ref.y+r)*a->cfg.width+ref.x,m.data+(size_t)r*m.stride,m.w);
        a->x=x+m.w+2u;a->y=y;a->shelf=shelf>m.h+2u?shelf:m.h+2u;
        if(ref.y<a->first)a->first=ref.y;
        if(ref.y+ref.h>a->last)a->last=ref.y+ref.h;
    }
    uint32_t id=a->used++;
    a->entries[id]=(atlas_entry){h,ref,flags,(uint8_t)len,columns};
    memcpy(a->keys+(size_t)id*a->cfg.max_key_bytes,text,len);a->slots[slot]=id+1u;*out=ref;return true;
}
bool esc_chx_atlas_mask(void *ctx,const char *text,size_t len,uint8_t columns,uint16_t flags,esc_chx_mask *out){
    esc_chx_atlas *a=ctx;esc_chx_atlas_ref r;
    if(!out||!esc_chx_atlas_lookup(ctx,text,len,columns,flags,&r))return false;
    if(!r.w){*out=(esc_chx_mask){0};return true;}
    size_t off=(size_t)r.y*a->cfg.width+r.x;
    *out=(esc_chx_mask){a->pixels+off,r.w,r.h,a->cfg.width,(size_t)a->cfg.width*a->cfg.height-off};return true;
}
bool esc_chx_atlas_peek(const esc_chx_atlas *a,esc_chx_atlas_view *out){
    if(!a||!out)return false;
    *out=(esc_chx_atlas_view){a->pixels,a->cfg.width,a->cfg.height,a->last>a->first?a->first:0,a->last>a->first?a->last-a->first:0,a->generation};return true;
}
void esc_chx_atlas_ack(esc_chx_atlas *a){if(a){a->first=a->cfg.height;a->last=0;}}
bool esc_chx_atlas_get_stats(const esc_chx_atlas *a,esc_chx_atlas_stats *out){
    if(!a||!out)return false;
    *out=(esc_chx_atlas_stats){a->hits,a->misses,a->probes,a->used,sizeof *a+(size_t)a->cfg.width*a->cfg.height+(size_t)a->cfg.entries*(sizeof(atlas_entry)+a->cfg.max_key_bytes)+(size_t)a->slot_count*sizeof(uint32_t)};return true;
}
