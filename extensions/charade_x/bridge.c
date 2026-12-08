/* SPDX-License-Identifier: MIT */
#define ESC_BUILDING 1
#include "escapade/escapade_chx.h"
/* This standalone bridge owns the Charade implementation TU. Define
 * ESC_CHX_EXTERNAL_CHARADE if the final program already supplies it. */
#ifndef ESC_CHX_EXTERNAL_CHARADE
#define CHARADE_IMPLEMENTATION
#endif
#include "charade_fx.h"
#include <stdlib.h>

struct esc_chx {
    charade_x_receiver receiver;
    charade_x_parser parser;
    charade_fx_client client;
    charade_cell8 *grids[3];
    charade_x_bank banks[2];
    charade_fx_pixel *pixels;
    uint64_t *scratch;
    uint64_t *receiver_words;
    size_t pixel_cap,scratch_cap;
    esc_chx_paint_config previous;
    uint8_t *out;
    size_t stride;
    bool finished, painted;
};
static esc_chx_status status_of(charade_status st) {
    switch(st) {
    case CHARADE_OK:return ESC_CHX_OK;
    case CHARADE_ERR_CAPACITY:return ESC_CHX_CAPACITY;
    case CHARADE_ERR_STATE:return ESC_CHX_STATE;
    case CHARADE_ERR_UNSUPPORTED:return ESC_CHX_UNSUPPORTED;
    default:return ESC_CHX_PROTOCOL;
    }
}
static charade_x_limits limits_of(const esc_chx_config *c) {
    return (charade_x_limits){c->features,c->max_cells,c->max_frame,c->max_styles,
        c->max_glyphs,c->max_paints,c->max_record,c->max_width,c->max_height,c->glyph_bytes};
}
static bool config_ok(const esc_chx_config *c) {
    return c && c->glyph_bytes<=CHARADE_CELL_TEXT_CAP && c->glyph_bytes<=16u &&
        charade_x_limits_valid(limits_of(c)) &&
        c->max_pixels<=SIZE_MAX/sizeof(charade_fx_pixel) &&
        c->max_scratch_words<=SIZE_MAX/sizeof(uint64_t) &&
        (c->max_pixels || !c->max_scratch_words);
}
esc_chx_status esc_chx_offer(const esc_chx_config *c,uint8_t out[ESC_CHX_HELLO_BYTES]) {
    if(!out||!config_ok(c))return ESC_CHX_INVALID;
    return status_of(charade_x_hello_encode(limits_of(c),out));
}
static void *array_alloc(size_t n,size_t item) {
    if(!n||n>SIZE_MAX/item)return NULL;
    return calloc(n,item);
}
void esc_chx_destroy(esc_chx *s) {
    if(!s)return;
    for(unsigned i=0;i<3u;++i)free(s->grids[i]);
    for(unsigned i=0;i<2u;++i){free(s->banks[i].styles);free(s->banks[i].glyphs);free(s->banks[i].paints);}
    free(s->pixels);free(s->scratch);free(s->receiver_words);free(s);
}
esc_chx_status esc_chx_create(const esc_chx_config *c,const uint8_t peer[ESC_CHX_HELLO_BYTES],
    esc_chx_mode mode,esc_chx **out) {
    if(!out)return ESC_CHX_INVALID;
    *out=NULL;
    if(!config_ok(c)||!peer)return ESC_CHX_INVALID;
    charade_x_limits other,l;
    charade_status st=charade_x_hello_decode(peer,&other);
    if(st!=CHARADE_OK)return status_of(st);
    st=charade_x_negotiate(limits_of(c),other,&l);
    if(st!=CHARADE_OK)return status_of(st);
    if(!charade_x_mode_valid(l,(charade_x_mode)mode))return ESC_CHX_UNSUPPORTED;
    esc_chx *s=calloc(1,sizeof(*s));if(!s)return ESC_CHX_MEMORY;
    esc_chx_status result=ESC_CHX_MEMORY;
    unsigned grids=c->max_pixels?3u:2u;
    for(unsigned i=0;i<grids;++i){s->grids[i]=array_alloc(l.max_cells,sizeof(*s->grids[i]));if(!s->grids[i])goto fail;}
    for(unsigned i=0;i<2u;++i){
        charade_x_bank *b=s->banks+i;
        b->style_cap=l.max_styles;b->glyph_cap=l.max_glyphs;b->paint_cap=l.max_paints;
        b->styles=array_alloc(b->style_cap,sizeof(*b->styles));
        b->glyphs=array_alloc(b->glyph_cap,sizeof(*b->glyphs));
        b->paints=array_alloc(b->paint_cap,sizeof(*b->paints));
        if(!b->styles||(b->glyph_cap&&!b->glyphs)||(b->paint_cap&&!b->paints))goto fail;
    }
    if(c->max_pixels){
        s->pixels=array_alloc(c->max_pixels,sizeof(*s->pixels));
        s->scratch=array_alloc(c->max_scratch_words,sizeof(*s->scratch));
        if(!s->pixels||(c->max_scratch_words&&!s->scratch))goto fail;
        s->pixel_cap=c->max_pixels;s->scratch_cap=c->max_scratch_words;
        st=charade_fx_client_init(&s->client,s->grids[2],l.max_cells);
        if(st!=CHARADE_OK){result=status_of(st);goto fail;}
    }
    st=charade_x_receiver_init(&s->receiver,l,s->grids[0],s->grids[1],l.max_cells,s->banks);
#ifdef CHARADE_X_SPARSE_RECEIVER
    /* Optional local scratch, bounded even when independently negotiated
     * max dimensions exceed the max-cell budget. Allocation failure leaves
     * the complete reference receiver enabled. */
    if(st==CHARADE_OK){
        size_t words,cap=(size_t)l.max_cells/4u+64u;
        if(charade_damage_words(l.max_width,l.max_height,&words)&&words<cap)cap=words;
        s->receiver_words=array_alloc(cap,sizeof(*s->receiver_words));
        if(s->receiver_words)st=charade_x_receiver_enable_sparse(&s->receiver,s->receiver_words,cap);
    }
#endif
    if(st==CHARADE_OK)st=charade_x_parser_init(&s->parser,&s->receiver,(charade_x_mode)mode);
    if(st!=CHARADE_OK){result=status_of(st);goto fail;}
    *out=s;return ESC_CHX_OK;
fail:esc_chx_destroy(s);return result;
}
esc_chx_status esc_chx_feed(esc_chx *s,const void *bytes,size_t len,size_t *consumed) {
    if(!consumed)return ESC_CHX_INVALID;
    *consumed=0;
    if(!s||(len&&!bytes))return ESC_CHX_INVALID;
    if(s->finished)return ESC_CHX_STATE;
    return status_of(charade_x_feed(&s->parser,bytes,len,consumed));
}
esc_chx_status esc_chx_finish(esc_chx *s) {
    if(!s)return ESC_CHX_INVALID;
    if(s->finished)return ESC_CHX_STATE;
    s->finished=true;return status_of(charade_x_finish(&s->parser));
}
esc_chx_status esc_chx_frame_info(const esc_chx *s,esc_chx_frame *out) {
    if(!s||!out)return ESC_CHX_INVALID;
    const charade_x_receiver *r=&s->receiver;
    if(!r->epoch)return ESC_CHX_STATE;
    *out=(esc_chx_frame){r->epoch,r->seq,r->width,r->height,r->cursor.x,r->cursor.y,
        r->cursor.visible,r->cursor.shape,r->failed,s->finished};return ESC_CHX_OK;
}
static uint16_t flags_of(uint16_t a) {
    uint16_t f=0;
    if(a&CHARADE_ATTR_BOLD)f|=ESC_ATTR_BOLD;
    if(a&CHARADE_ATTR_ITALIC)f|=ESC_ATTR_ITALIC;
    if(a&CHARADE_ATTR_UNDERLINE)f|=ESC_ATTR_UNDERLINE;
    if(a&CHARADE_ATTR_STRIKE)f|=ESC_ATTR_STRIKETHROUGH;
    if(a&CHARADE_ATTR_FAINT)f|=ESC_ATTR_DIM;
    if(a&CHARADE_ATTR_REVERSE)f|=ESC_ATTR_REVERSE;
    if(a&CHARADE_ATTR_CONCEAL)f|=ESC_ATTR_HIDDEN;
    if(a&CHARADE_ATTR_BLINK)f|=ESC_ATTR_BLINK;
    return f;
}
static uint32_t color_of(charade_color c,const uint8_t fallback[3]) {
    uint8_t rgb[3]={fallback[0],fallback[1],fallback[2]};
    if(c.kind==CHARADE_COLOR_RGB){rgb[0]=c.r;rgb[1]=c.g;rgb[2]=c.b;}
    else if(c.kind!=CHARADE_COLOR_DEFAULT)charade_xterm256_rgb(c.index,rgb,rgb+1,rgb+2);
    return ((uint32_t)rgb[0]<<24u)|((uint32_t)rgb[1]<<16u)|((uint32_t)rgb[2]<<8u)|255u;
}
esc_chx_status esc_chx_copy_cells(const esc_chx *s,esc_cell *dst,size_t cap,
    const uint8_t fg[3],const uint8_t bg[3]) {
    if(!s||!dst||!fg||!bg)return ESC_CHX_INVALID;
    const charade_x_receiver *r=&s->receiver;
    if(!r->epoch)return ESC_CHX_STATE;
    size_t n=(size_t)r->width*r->height;if(cap<n)return ESC_CHX_CAPACITY;
    const charade_x_bank *b=r->bank+r->active;
    for(size_t i=0;i<n;++i){
        charade_cell8 v=r->front[i];const charade_style *st=&b->styles[v.style].base;
        esc_cell c={0};c.attrs.fg=color_of(st->fg,fg);c.attrs.bg=color_of(st->bg,bg);
        c.attrs.flags=flags_of(st->attrs);c.attrs.underline_style=(st->attrs&CHARADE_ATTR_UNDERLINE)?1u:0u;
        c.width=v.width;
        if(v.flags!=CHARADE_CELL8_CONT){
            if(v.glyph&CHARADE_GLYPH_POOL){
                const charade_glyph_entry *g=&b->glyphs[v.glyph&~CHARADE_GLYPH_POOL];
                size_t at=0;while(at<g->len){uint32_t cp;size_t used;
                    /* Receiver guarantees valid UTF-8 and <=16 bytes, so at
                     * most 16 scalars. No truncation of the logical glyph. */
                    if(charade_utf8_decode(g->text+at,g->len-at,&cp,&used)!=CHARADE_OK||c.grapheme_len>=16u)return ESC_CHX_PROTOCOL;
                    if(!c.grapheme_len)c.codepoint=cp;else c.combining[c.grapheme_len-1u]=cp;
                    ++c.grapheme_len;at+=used;
                }
            }else{c.codepoint=v.glyph;c.grapheme_len=1;}
        }
        dst[i]=c;
    }
    return ESC_CHX_OK;
}
struct glyph_context {const esc_chx_paint_config *cfg;bool failed;};
static charade_status glyph_adapter(void *opaque,charade_str text,uint8_t columns,uint16_t attrs,charade_fx_mask *out) {
    struct glyph_context *g=opaque;esc_chx_mask m={0};
    if(!g->cfg->glyph(g->cfg->ctx,text.data,text.len,columns,flags_of(attrs),&m)){
        g->failed=true;return CHARADE_ERR_IO;
    }
    *out=(charade_fx_mask){m.data,m.w,m.h,m.stride,m.cap};
    if(!charade_fx_mask_valid(*out)){g->failed=true;return CHARADE_ERR_INVALID_ARGUMENT;}
    return CHARADE_OK;
}
static bool same_config(const esc_chx_paint_config *a,const esc_chx_paint_config *b) {
    return a->cell_w==b->cell_w&&a->cell_h==b->cell_h&&!memcmp(a->fg,b->fg,3)&&!memcmp(a->bg,b->bg,3)&&
        a->glyph==b->glyph&&a->ctx==b->ctx&&a->font_generation==b->font_generation;
}
esc_chx_status esc_chx_render(esc_chx *s,const esc_chx_paint_config *cfg,
    uint64_t elapsed_ms,bool reduced_motion,bool force,uint8_t *rgba,size_t stride,size_t cap,esc_chx_rect *dirty) {
    if(!s||!cfg||!rgba||!dirty||!cfg->glyph||!cfg->cell_w||!cfg->cell_h||cfg->cell_w>256u||cfg->cell_h>256u)return ESC_CHX_INVALID;
    if(!s->pixels)return ESC_CHX_UNSUPPORTED;
    const charade_x_receiver *r=&s->receiver;
    if(!r->epoch)return ESC_CHX_STATE;
    uint32_t w=(uint32_t)r->width*cfg->cell_w,h=(uint32_t)r->height*cfg->cell_h;
    if(!w||!h||h>s->pixel_cap/w||(uint64_t)w*4u>SIZE_MAX||stride<(size_t)w*4u||h>cap/stride)return ESC_CHX_CAPACITY;
    struct glyph_context gc={cfg,false};
    charade_fx_config fx={cfg->cell_w,cfg->cell_h,{0},{0},glyph_adapter,&gc,s->scratch,s->scratch_cap};
    memcpy(fx.fg,cfg->fg,3);memcpy(fx.bg,cfg->bg,3);
    force=force||!s->painted||!same_config(&s->previous,cfg)||s->out!=rgba||s->stride!=stride;
    charade_fx_rect d;
    charade_status st=charade_fx_client_present(&s->client,r,&fx,
        (charade_fx_surface){s->pixels,w,h,w,s->pixel_cap},(charade_fx_time){elapsed_ms,reduced_motion},force,&d);
    if(st!=CHARADE_OK)return gc.failed?ESC_CHX_GLYPH:status_of(st);
    for(uint32_t y=d.y;y<d.y+d.h;++y)for(uint32_t x=d.x;x<d.x+d.w;++x)
        charade_fx_export(s->pixels[(size_t)y*w+x],rgba+(size_t)y*stride+(size_t)x*4u);
    s->previous=*cfg;s->out=rgba;s->stride=stride;s->painted=true;
    *dirty=(esc_chx_rect){d.x,d.y,d.w,d.h};return ESC_CHX_OK;
}

#include "escapade/escapade_chx_gpu.h"
static void gpu_brush(esc_chx_gpu_instance *p,charade_fx_brush b,float opacity) {
    p->brush_box[0]=(float)b.x;p->brush_box[1]=(float)b.y;p->brush_box[2]=(float)b.w;p->brush_box[3]=(float)b.h;
    p->brush_info[0]=(float)b.kind;p->brush_info[1]=(float)b.count;p->brush_info[2]=(float)b.c;p->brush_info[3]=(float)b.s;
    for(unsigned i=0;i<b.count;++i){charade_fx_pixel c=b.stop[i];p->positions[i]=(float)b.pos[i];
        p->stops[i][0]=c.r*c.a;p->stops[i][1]=c.g*c.a;p->stops[i][2]=c.b*c.a;p->stops[i][3]=c.a;}
    p->meta[0]=(float)b.phase;p->meta[1]=opacity;
}
static void gpu_geometry(esc_chx_gpu_instance *p,charade_fx_transform t) {
    p->geom[0]=(float)t.cx;p->geom[1]=(float)t.cy;p->geom[2]=(float)t.w;p->geom[3]=(float)t.h;
    p->transform[0]=(float)t.c;p->transform[1]=(float)t.s;p->transform[2]=(float)t.kx;p->transform[3]=(float)t.ky;
}
esc_chx_status esc_chx_gpu_build(const esc_chx *s,const esc_chx_gpu_config *cfg,
    uint64_t elapsed_ms,bool reduced_motion,esc_chx_gpu_instance *background,size_t bg_cap,
    esc_chx_gpu_instance *ink,size_t ink_cap,esc_chx_gpu_batch *batch) {
    if(!s||!cfg||!batch||!background||!ink||!cfg->atlas||!cfg->cell_w||!cfg->cell_h||
       cfg->cell_w>256u||cfg->cell_h>256u||!cfg->atlas_w||!cfg->atlas_h||cfg->atlas_w>4096u||cfg->atlas_h>4096u)return ESC_CHX_INVALID;
    const charade_x_receiver *r=&s->receiver;if(!r->epoch)return ESC_CHX_STATE;
    uint32_t vw=(uint32_t)r->width*cfg->cell_w,vh=(uint32_t)r->height*cfg->cell_h;
    if(vw>16384u||vh>16384u)return ESC_CHX_UNSUPPORTED;
    const charade_x_bank *bank=r->bank+r->active;
    size_t n=(size_t)r->width*r->height,possible_ink=0;
    for(size_t i=0;i<n;++i){charade_cell8 c=r->front[i];const charade_x_style *st=&bank->styles[c.style];
        if(st->blend||st->decoration||st->glow||(st->base.attrs&(CHARADE_ATTR_UNDERLINE|CHARADE_ATTR_STRIKE|CHARADE_ATTR_OVERLINE)))return ESC_CHX_UNSUPPORTED;
        if(!c.flags&&c.glyph!=' '&&!(st->base.attrs&CHARADE_ATTR_CONCEAL))++possible_ink;
    }
    if(bg_cap<n||ink_cap<possible_ink)return ESC_CHX_CAPACITY;
    charade_fx_config fx={.cell_w=cfg->cell_w,.cell_h=cfg->cell_h};memcpy(fx.fg,cfg->fg,3);memcpy(fx.bg,cfg->bg,3);
    charade_fx_time time={elapsed_ms,reduced_motion};size_t ni=0;
    for(uint32_t y=0;y<r->height;++y)for(uint32_t x=0;x<r->width;++x){
        size_t i=(size_t)y*r->width+x;charade_cell8 c=r->front[i];const charade_x_style *st=&bank->styles[c.style];
        bool rev=(st->base.attrs&CHARADE_ATTR_REVERSE)!=0;unsigned width=c.flags?2u:c.width;uint32_t owner=c.flags?x-1u:x;
        double phase=charade_fx_phase(st,time);float opacity=(float)st->opacity/255.0f;
        if(st->animation==1u)opacity*=charade_fx_pulse(phase);
        double ph=st->animation==2u?phase:0.0;
        esc_chx_gpu_instance *p=background+i;memset(p,0,sizeof *p);
        double px=(double)x*cfg->cell_w,py=(double)y*cfg->cell_h;
        gpu_geometry(p,(charade_fx_transform){px+cfg->cell_w*0.5,py+cfg->cell_h*0.5,cfg->cell_w,cfg->cell_h,1,0,1,1,0});
        charade_fx_pixel bc=rev?charade_fx_color(st->base.fg,fx.fg):charade_fx_color(st->base.bg,fx.bg);
        gpu_brush(p,charade_fx_brush_make(charade_fx_paint_ref(bank,rev?st->fg_paint:st->bg_paint),bc,&fx,vw,vh,
            (double)owner*cfg->cell_w,py,(double)width*cfg->cell_w,cfg->cell_h,ph),opacity);
        if(c.flags||c.glyph==' '||(st->base.attrs&CHARADE_ATTR_CONCEAL))continue;
        char text[4];charade_str g;
        if(c.glyph&CHARADE_GLYPH_POOL){const charade_glyph_entry *entry=&bank->glyphs[c.glyph&~CHARADE_GLYPH_POOL];g=(charade_str){entry->text,entry->len};}
        else{size_t len=charade_compact_scalar_utf8(c.glyph,text);g=(charade_str){text,len};}
        esc_chx_atlas_ref a={0};if(!cfg->atlas(cfg->ctx,g.data,g.len,c.width,flags_of(st->base.attrs),&a))return ESC_CHX_GLYPH;
        if(!a.w||!a.h){if(a.w||a.h||a.x||a.y)return ESC_CHX_GLYPH;continue;}
        if(a.x>=cfg->atlas_w||a.y>=cfg->atlas_h||a.w>cfg->atlas_w-a.x||a.h>cfg->atlas_h-a.y)return ESC_CHX_GLYPH;
        p=ink+ni++;memset(p,0,sizeof *p);charade_fx_transform t=charade_fx_transform_make(&fx,st,x,y,c.width);gpu_geometry(p,t);
        charade_fx_pixel fc=rev?charade_fx_color(st->base.bg,fx.bg):charade_fx_color(st->base.fg,fx.fg);
        if(st->base.attrs&CHARADE_ATTR_FAINT)opacity*=0.5f;
        gpu_brush(p,charade_fx_brush_make(charade_fx_paint_ref(bank,rev?st->bg_paint:st->fg_paint),fc,&fx,vw,vh,px,py,t.w,t.h,ph),opacity);
        p->meta[2]=1.0f;p->atlas[0]=(float)a.x;p->atlas[1]=(float)a.y;p->atlas[2]=(float)a.w;p->atlas[3]=(float)a.h;
    }
    charade_fx_pixel clear=charade_fx_color(charade_color_default(),fx.bg);
    *batch=(esc_chx_gpu_batch){n,ni,vw,vh,{clear.r,clear.g,clear.b,clear.a}};return ESC_CHX_OK;
}

#include "escapade/escapade_chx_retained.h"
struct esc_chx_retained {
    const esc_chx *s;
    charade_cell8 *snapshot;
    esc_chx_instance16 *instances;
    esc_chx_gpu_style *styles;
    esc_chx_gpu_paint *paints;
    esc_chx_gpu_range *ranges;
    esc_chx_gpu_config config;
    uint64_t generation;
    uint32_t epoch,seq,cols,rows;
    size_t ns,np;
    float clear[4];
    bool valid;
};
void esc_chx_retained_destroy(esc_chx_retained *p) {
    if(!p)return;
    free(p->snapshot);free(p->instances);free(p->styles);free(p->paints);free(p->ranges);free(p);
}
esc_chx_retained *esc_chx_retained_create(const esc_chx *s) {
    if(!s)return NULL;
    esc_chx_retained *p=calloc(1,sizeof *p);if(!p)return NULL;
    charade_x_limits l=s->receiver.limits;p->s=s;
    p->snapshot=array_alloc(l.max_cells,sizeof *p->snapshot);
    p->instances=array_alloc(l.max_cells,sizeof *p->instances);
    p->ranges=array_alloc(l.max_cells,sizeof *p->ranges);
    p->styles=array_alloc(l.max_styles,sizeof *p->styles);
    p->paints=array_alloc(l.max_paints,sizeof *p->paints);
    if(!p->snapshot||!p->instances||!p->ranges||!p->styles||(l.max_paints&&!p->paints)){
        esc_chx_retained_destroy(p);return NULL;
    }return p;
}
void esc_chx_retained_invalidate(esc_chx_retained *p){if(p)p->valid=false;}
static bool retained_cfg_equal(const esc_chx_gpu_config *a,const esc_chx_gpu_config *b){
    return a->cell_w==b->cell_w&&a->cell_h==b->cell_h&&a->atlas_w==b->atlas_w&&a->atlas_h==b->atlas_h&&
        a->atlas==b->atlas&&a->ctx==b->ctx&&!memcmp(a->fg,b->fg,3)&&!memcmp(a->bg,b->bg,3);
}
static bool retained_supported(const charade_x_style *s){
    return !s->blend&&!s->decoration&&!s->glow&&!(s->base.attrs&(CHARADE_ATTR_UNDERLINE|CHARADE_ATTR_STRIKE|CHARADE_ATTR_OVERLINE));
}
static void retained_color(float v[4],charade_fx_pixel c){v[0]=c.r*c.a;v[1]=c.g*c.a;v[2]=c.b*c.a;v[3]=c.a;}
static void retained_style(esc_chx_gpu_style *d,const charade_x_style *s,const charade_fx_config *fx){
    charade_fx_transform t=charade_fx_transform_make(fx,s,0,0,1);
    bool rev=(s->base.attrs&CHARADE_ATTR_REVERSE)!=0;
    d->v[0][0]=(float)t.c;d->v[0][1]=(float)t.s;d->v[0][2]=(float)t.kx;d->v[0][3]=(float)t.ky;
    d->v[1][0]=(float)s->baseline/1000.0f;d->v[1][1]=(float)s->opacity/255.0f;
    d->v[1][2]=(float)s->animation;d->v[1][3]=(float)s->period_ms;
    charade_fx_pixel fg=charade_fx_color(s->base.fg,fx->fg),bg=charade_fx_color(s->base.bg,fx->bg);
    retained_color(d->v[2],rev?bg:fg);retained_color(d->v[3],rev?fg:bg);
    d->v[4][0]=(float)(rev?s->bg_paint:s->fg_paint);d->v[4][1]=(float)(rev?s->fg_paint:s->bg_paint);
    d->v[4][2]=(s->base.attrs&CHARADE_ATTR_FAINT)?0.5f:1.0f;d->v[4][3]=0.0f;
}
static void retained_paint(esc_chx_gpu_paint *d,const charade_x_paint *s,const charade_fx_config *fx,uint32_t w,uint32_t h){
    charade_fx_brush b=charade_fx_brush_make(s,(charade_fx_pixel){0,0,0,0},fx,w,h,0,0,1,1,0);
    memset(d,0,sizeof *d);
    d->v[0][0]=(float)b.x;d->v[0][1]=(float)b.y;d->v[0][2]=(float)b.w;d->v[0][3]=(float)b.h;
    d->v[1][0]=(float)b.kind;d->v[1][1]=(float)b.count;d->v[1][2]=(float)b.c;d->v[1][3]=(float)b.s;
    for(unsigned i=0;i<b.count;++i){d->v[2][i]=(float)b.pos[i];retained_color(d->v[3+i],b.stop[i]);}
    d->v[7][0]=(float)s->scope;
}
static esc_chx_status retained_instance(esc_chx_instance16 *d,const charade_x_bank *b,const esc_chx_gpu_config *cfg,
        charade_cell8 c,size_t i,bool reuse,esc_chx_instance16 old){
    const charade_x_style *s=b->styles+c.style;
    unsigned width=c.flags?2u:c.width;
    *d=(esc_chx_instance16){(uint32_t)i,(uint32_t)c.style|(width<<16u)|(c.flags?1u<<18u:0u),0,0};
    if(c.flags||c.glyph==' '||(s->base.attrs&CHARADE_ATTR_CONCEAL))return ESC_CHX_OK;
    if(reuse){d->atlas_xy=old.atlas_xy;d->atlas_wh=old.atlas_wh;return ESC_CHX_OK;}
    char text[4];charade_str g;
    if(c.glyph&CHARADE_GLYPH_POOL){const charade_glyph_entry *entry=b->glyphs+(c.glyph&~CHARADE_GLYPH_POOL);g=(charade_str){entry->text,entry->len};}
    else{size_t len=charade_compact_scalar_utf8(c.glyph,text);g=(charade_str){text,len};}
    esc_chx_atlas_ref a={0};if(!cfg->atlas(cfg->ctx,g.data,g.len,c.width,flags_of(s->base.attrs),&a))return ESC_CHX_GLYPH;
    if(!a.w||!a.h){return a.w||a.h||a.x||a.y?ESC_CHX_GLYPH:ESC_CHX_OK;}
    if(a.x>=cfg->atlas_w||a.y>=cfg->atlas_h||a.w>cfg->atlas_w-a.x||a.h>cfg->atlas_h-a.y)return ESC_CHX_GLYPH;
    d->atlas_xy=a.x|(a.y<<16u);d->atlas_wh=a.w|(a.h<<16u);return ESC_CHX_OK;
}
esc_chx_status esc_chx_retained_prepare(esc_chx_retained *p,const esc_chx_gpu_config *cfg,uint64_t gen,esc_chx_retained_batch *out){
    if(!p)return ESC_CHX_INVALID;
    if(!cfg||!out||!cfg->atlas||!cfg->cell_w||!cfg->cell_h||cfg->cell_w>256u||cfg->cell_h>256u||
       !cfg->atlas_w||!cfg->atlas_h||cfg->atlas_w>4096u||cfg->atlas_h>4096u){p->valid=false;return ESC_CHX_INVALID;}
    const charade_x_receiver *r=&p->s->receiver;if(!r->epoch){p->valid=false;return ESC_CHX_STATE;}
    uint32_t w=(uint32_t)r->width*cfg->cell_w,h=(uint32_t)r->height*cfg->cell_h;
    if(w>16384u||h>16384u){p->valid=false;return ESC_CHX_UNSUPPORTED;}
    bool full=!p->valid||p->epoch!=r->epoch||p->cols!=r->width||p->rows!=r->height||p->generation!=gen||!retained_cfg_equal(&p->config,cfg);
    size_t n=(size_t)r->width*r->height,ns=r->styles,np=r->paints,si=full?0:p->ns,pi=full?0:p->np,nr=0;
    charade_fx_config fx={.cell_w=cfg->cell_w,.cell_h=cfg->cell_h};memcpy(fx.fg,cfg->fg,3);memcpy(fx.bg,cfg->bg,3);
    const charade_x_bank *b=r->bank+r->active;
    if(full||p->seq!=r->seq){
        /* Preflight support before callbacks or writes. Existing unsupported
         * styles are permitted if not referenced by the committed grid. */
        /* Whole clean 64-cell blocks can skip both validation and rebuilding.
         * Preflight all changed blocks before invoking the atlas provider. */
        for(size_t first=0;first<n;){
            size_t count=n-first<64u?n-first:64u;
            if(full||memcmp(r->front+first,p->snapshot+first,count*sizeof *p->snapshot)){
                for(size_t i=first;i<first+count;++i)if(!retained_supported(b->styles+r->front[i].style)){
                    p->valid=false;return ESC_CHX_UNSUPPORTED;
                }
            }first+=count;
        }
        for(size_t i=si;i<ns;++i)retained_style(p->styles+i,b->styles+i,&fx);
        for(size_t i=pi;i<np;++i)retained_paint(p->paints+i,b->paints+i,&fx,w,h);
        for(size_t first=0;first<n;){
            size_t count=n-first<64u?n-first:64u;
            if(full||memcmp(r->front+first,p->snapshot+first,count*sizeof *p->snapshot)){
                for(size_t i=first;i<first+count;++i){
                    charade_cell8 c=r->front[i],old=p->snapshot[i];
                    if(!full&&!memcmp(&c,&old,sizeof c))continue;
                    bool reuse=!full&&old.glyph==c.glyph&&old.width==c.width&&old.flags==c.flags&&
                        flags_of(b->styles[old.style].base.attrs)==flags_of(b->styles[c.style].base.attrs);
                    esc_chx_instance16 v;esc_chx_status st=retained_instance(&v,b,cfg,c,i,reuse,p->instances[i]);
                    if(st!=ESC_CHX_OK){p->valid=false;return st;}
                    p->snapshot[i]=c;
                    if(full||memcmp(&v,p->instances+i,sizeof v)){
                        p->instances[i]=v;
                        if(nr&&p->ranges[nr-1u].first+p->ranges[nr-1u].count==i)++p->ranges[nr-1u].count;
                        else p->ranges[nr++]=(esc_chx_gpu_range){(uint32_t)i,1};
                    }
                }
            }first+=count;
        }
        charade_fx_pixel clear=charade_fx_color(charade_color_default(),cfg->bg);
        p->clear[0]=clear.r;p->clear[1]=clear.g;p->clear[2]=clear.b;p->clear[3]=clear.a;
        p->config=*cfg;p->generation=gen;p->epoch=r->epoch;p->seq=r->seq;p->cols=r->width;p->rows=r->height;p->ns=ns;p->np=np;p->valid=true;
    }
    *out=(esc_chx_retained_batch){p->instances,p->styles,p->paints,p->ranges,n,ns,np,nr,si,pi,r->width,r->height,w,h,{p->clear[0],p->clear[1],p->clear[2],p->clear[3]},full};
    return ESC_CHX_OK;
}
