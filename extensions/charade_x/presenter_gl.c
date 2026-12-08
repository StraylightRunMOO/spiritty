/* SPDX-License-Identifier: MIT */
#include "escapade/escapade_chx_gl.h"
#include "chx_shaders_embed.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
/* GL ABI types. No platform GL headers or link dependency. */
typedef unsigned int E;
typedef unsigned int U;
typedef int I;
typedef unsigned char B;
typedef float F;
typedef ptrdiff_t Z;
#if defined(_WIN32)
#define CALL __stdcall
#else
#define CALL
#endif
#define GL_FUNCTIONS(X) \
 X(E,GetError,(void)) \
 X(void,GetIntegerv,(E,I *)) \
 X(U,CreateShader,(E)) \
 X(void,ShaderSource,(U,I,const char *const *,const I *)) \
 X(void,CompileShader,(U)) \
 X(void,GetShaderiv,(U,E,I *)) \
 X(void,GetShaderInfoLog,(U,I,I *,char *)) \
 X(void,DeleteShader,(U)) \
 X(U,CreateProgram,(void)) \
 X(void,AttachShader,(U,U)) \
 X(void,LinkProgram,(U)) \
 X(void,GetProgramiv,(U,E,I *)) \
 X(void,GetProgramInfoLog,(U,I,I *,char *)) \
 X(void,DeleteProgram,(U)) \
 X(void,UseProgram,(U)) \
 X(I,GetUniformLocation,(U,const char *)) \
 X(void,Uniform1i,(I,I)) \
 X(void,Uniform1ui,(I,U)) \
 X(void,Uniform2ui,(I,U,U)) \
 X(void,Uniform2f,(I,F,F)) \
 X(void,GenVertexArrays,(I,U *)) \
 X(void,DeleteVertexArrays,(I,const U *)) \
 X(void,BindVertexArray,(U)) \
 X(void,GenBuffers,(I,U *)) \
 X(void,DeleteBuffers,(I,const U *)) \
 X(void,BindBuffer,(E,U)) \
 X(void,BufferData,(E,Z,const void *,E)) \
 X(void,BufferSubData,(E,Z,Z,const void *)) \
 X(void,EnableVertexAttribArray,(U)) \
 X(void,VertexAttribIPointer,(U,I,E,I,const void *)) \
 X(void,VertexAttribDivisor,(U,U)) \
 X(void,GenTextures,(I,U *)) \
 X(void,DeleteTextures,(I,const U *)) \
 X(void,ActiveTexture,(E)) \
 X(void,BindTexture,(E,U)) \
 X(void,BindSampler,(U,U)) \
 X(void,TexParameteri,(E,E,I)) \
 X(void,TexImage2D,(E,I,I,I,I,I,E,E,const void *)) \
 X(void,TexSubImage2D,(E,I,I,I,I,I,E,E,const void *)) \
 X(void,PixelStorei,(E,I)) \
 X(void,Viewport,(I,I,I,I)) \
 X(void,ClearColor,(F,F,F,F)) \
 X(void,Clear,(E)) \
 X(void,Enable,(E)) \
 X(void,Disable,(E)) \
 X(void,BlendFunc,(E,E)) \
 X(void,BlendEquation,(E)) \
 X(void,ColorMask,(B,B,B,B)) \
 X(void,DrawArraysInstanced,(E,I,I,I))
#define FIELD(ret,name,args) ret (CALL *name) args;
typedef struct {GL_FUNCTIONS(FIELD)} gl_api;
#undef FIELD
struct esc_chx_gl {
    gl_api g;
    esc_chx_retained *plan;
    esc_chx_atlas *atlas;
    U program,vao,vbo,tex[3];
    I viewport,cell,cols,clock,reduced,ink;
    uint16_t cw,ch;
    I texture_limit,style_rows,paint_rows;
    size_t vbo_cells;
    bool gles,atlas_resident;
};
enum {TEX=0x0de1,TEX0=0x84c0,ARRAY=0x8892,UNPACK=0x88ec,
      RGBA=0x1908,RED=0x1903,R8=0x8229,RGBA32F=0x8814,
      FLOAT=0x1406,UBYTE=0x1401,UINT=0x1405};
static void message(char *log,size_t cap,const char *s){if(log&&cap)(void)snprintf(log,cap,"%s",s);}
static bool load(gl_api *g,void *(*loader)(const char *)){
#define LOAD(ret,name,args) do{void *v=loader("gl" #name); if(!v)return false; \
    _Static_assert(sizeof g->name==sizeof v,"GL loader pointer ABI");memcpy(&g->name,&v,sizeof v);}while(0);
    GL_FUNCTIONS(LOAD)
#undef LOAD
    return true;
}
static U shader(gl_api *g,E kind,const char *prefix,const char *body,char *log,size_t cap){
    U s=g->CreateShader(kind);if(!s)return 0;
    const char *src[]={prefix,body};g->ShaderSource(s,2,src,NULL);g->CompileShader(s);
    I ok=0;g->GetShaderiv(s,0x8b81,&ok);if(ok)return s;
    if(log&&cap){g->GetShaderInfoLog(s,(I)(cap>INT_MAX?INT_MAX:cap),NULL,log);log[cap-1]='\0';}
    g->DeleteShader(s);return 0;
}
static void texture(esc_chx_gl *p,unsigned unit){
    gl_api *g=&p->g;g->ActiveTexture(TEX0+unit);g->BindTexture(TEX,p->tex[unit]);g->BindSampler(unit,0);
}
void esc_chx_gl_invalidate(esc_chx_gl *p){if(p){esc_chx_retained_invalidate(p->plan);p->vbo_cells=0;p->style_rows=p->paint_rows=0;p->atlas_resident=false;}}
void esc_chx_gl_abandon(esc_chx_gl *p){if(p){esc_chx_retained_destroy(p->plan);free(p);}}
void esc_chx_gl_destroy(esc_chx_gl *p){if(p){gl_api *g=&p->g;g->DeleteTextures(3,p->tex);if(p->vbo)g->DeleteBuffers(1,&p->vbo);if(p->vao)g->DeleteVertexArrays(1,&p->vao);if(p->program)g->DeleteProgram(p->program);esc_chx_gl_abandon(p);}}
esc_chx_gl *esc_chx_gl_create(const esc_chx *session,esc_chx_atlas *atlas,uint16_t cw,uint16_t ch,void *(*loader)(const char *),bool gles,char *log,size_t cap){
    message(log,cap,"");esc_chx_atlas_view av;
    if(!session||!atlas||!loader||!cw||!ch||cw>256u||ch>256u||!esc_chx_atlas_peek(atlas,&av)){message(log,cap,"invalid presenter configuration");return NULL;}
    esc_chx_gl *p=calloc(1,sizeof *p);if(!p){message(log,cap,"allocation failed");return NULL;}
    if(!load(&p->g,loader)){message(log,cap,"missing GL entry point");free(p);return NULL;}
    gl_api *g=&p->g;p->gles=gles;p->atlas=atlas;p->cw=cw;p->ch=ch;
    if(g->GetError()){message(log,cap,"GL error pending at entry");free(p);return NULL;}
    g->GetIntegerv(0x0d33,&p->texture_limit);
    if(p->texture_limit<8||av.width>(uint32_t)p->texture_limit||av.height>(uint32_t)p->texture_limit){message(log,cap,"atlas exceeds GL texture limit");free(p);return NULL;}
    p->plan=esc_chx_retained_create(session);if(!p->plan){message(log,cap,"retained plan allocation failed");free(p);return NULL;}
    const char *prefix=gles?"#version 300 es\nprecision highp float;\nprecision highp int;\n":"#version 330 core\n";
    U vs=shader(g,0x8b31,prefix,esc_shader_chx_retained_v,log,cap),fs=0;
    if(vs)fs=shader(g,0x8b30,prefix,esc_shader_chx_f,log,cap);
    if(!vs||!fs){if(vs)g->DeleteShader(vs);esc_chx_gl_destroy(p);return NULL;}
    p->program=g->CreateProgram();if(p->program){g->AttachShader(p->program,vs);g->AttachShader(p->program,fs);g->LinkProgram(p->program);}
    g->DeleteShader(vs);g->DeleteShader(fs);
    I ok=0;if(p->program)g->GetProgramiv(p->program,0x8b82,&ok);
    if(!ok){if(p->program&&log&&cap){g->GetProgramInfoLog(p->program,(I)(cap>INT_MAX?INT_MAX:cap),NULL,log);log[cap-1]='\0';}esc_chx_gl_destroy(p);return NULL;}
    g->UseProgram(p->program);
#define LOC(field,name) do{p->field=g->GetUniformLocation(p->program,name);if(p->field<0){message(log,cap,"missing shader uniform " name);esc_chx_gl_destroy(p);return NULL;}}while(0)
    LOC(viewport,"u_viewport");LOC(cell,"u_cell");LOC(cols,"u_cols");LOC(clock,"u_clock");LOC(reduced,"u_reduced");LOC(ink,"u_ink");
#undef LOC
    g->Uniform1i(g->GetUniformLocation(p->program,"u_atlas"),0);g->Uniform1i(g->GetUniformLocation(p->program,"u_styles"),1);g->Uniform1i(g->GetUniformLocation(p->program,"u_paints"),2);
    g->GenVertexArrays(1,&p->vao);g->GenBuffers(1,&p->vbo);g->GenTextures(3,p->tex);
    g->BindVertexArray(p->vao);g->BindBuffer(ARRAY,p->vbo);g->EnableVertexAttribArray(0);g->VertexAttribIPointer(0,4,UINT,16,NULL);g->VertexAttribDivisor(0,1);
    for(unsigned i=0;i<3;++i){texture(p,i);g->TexParameteri(TEX,0x2801,0x2600);g->TexParameteri(TEX,0x2800,0x2600);g->TexParameteri(TEX,0x2802,0x812f);g->TexParameteri(TEX,0x2803,0x812f);}
    if(!p->vao||!p->vbo||!p->tex[0]||!p->tex[1]||!p->tex[2]||g->GetError()){message(log,cap,"GL resource initialization failed");esc_chx_gl_destroy(p);return NULL;}
    return p;
}
static size_t table(esc_chx_gl *p,unsigned unit,I width,I *capacity,size_t count,size_t first,const void *data){
    gl_api *g=&p->g;texture(p,unit);
    I need=count?(I)count:1;
    if(*capacity<need){I n=*capacity?*capacity:1;while(n<need)n=n>p->texture_limit/2?p->texture_limit:n*2;
        g->TexImage2D(TEX,0,RGBA32F,width,n,0,RGBA,FLOAT,NULL);*capacity=n;first=0;}
    if(first<count){size_t row=(size_t)width*4u*sizeof(float);g->TexSubImage2D(TEX,0,0,(I)first,width,(I)(count-first),RGBA,FLOAT,(const uint8_t *)data+first*row);return (count-first)*row;}
    return 0;
}
esc_chx_status esc_chx_gl_draw(esc_chx_gl *p,const uint8_t fg[3],const uint8_t bg[3],uint64_t ms,bool reduced,esc_chx_gl_stats *stats){
    if(!p||!fg||!bg)return ESC_CHX_INVALID;
    esc_chx_atlas_view av;if(!esc_chx_atlas_peek(p->atlas,&av))return ESC_CHX_STATE;
    esc_chx_gpu_config cfg={p->cw,p->ch,{0},{0},av.width,av.height,esc_chx_atlas_lookup,p->atlas};memcpy(cfg.fg,fg,3);memcpy(cfg.bg,bg,3);
    esc_chx_retained_batch b;esc_chx_status st=esc_chx_retained_prepare(p->plan,&cfg,av.generation,&b);if(st!=ESC_CHX_OK)return st;
    if(b.cells>INT_MAX||b.cells>(size_t)PTRDIFF_MAX/sizeof *b.instances||b.style_count>(size_t)p->texture_limit||b.paint_count>(size_t)p->texture_limit){esc_chx_gl_invalidate(p);return ESC_CHX_CAPACITY;}
    gl_api *g=&p->g;if(g->GetError()){esc_chx_gl_invalidate(p);return ESC_CHX_STATE;}
    esc_chx_gl_stats r={0};r.full=b.full;
    /* Explicit unpack state: the caller may previously have used a PBO. */
    g->BindBuffer(UNPACK,0);g->PixelStorei(0x0cf5,1);g->PixelStorei(0x0cf2,0);g->PixelStorei(0x0cf3,0);g->PixelStorei(0x0cf4,0);
    if(!p->gles){g->PixelStorei(0x0cf0,0);g->PixelStorei(0x0cf1,0);}
    g->BindVertexArray(p->vao);g->BindBuffer(ARRAY,p->vbo);
    if(p->vbo_cells!=b.cells){g->BufferData(ARRAY,(Z)(b.cells*sizeof *b.instances),b.instances,0x88e8);p->vbo_cells=b.cells;r.instance_bytes=b.cells*sizeof *b.instances;r.instance_uploads=1;}
    else for(size_t i=0;i<b.range_count;++i){const esc_chx_gpu_range *q=b.ranges+i;size_t bytes=(size_t)q->count*sizeof *b.instances;g->BufferSubData(ARRAY,(Z)((size_t)q->first*sizeof *b.instances),(Z)bytes,b.instances+q->first);r.instance_bytes+=bytes;++r.instance_uploads;}
    r.style_bytes=table(p,1,5,&p->style_rows,b.style_count,b.style_first,b.styles);
    r.paint_bytes=table(p,2,8,&p->paint_rows,b.paint_count,b.paint_first,b.paints);
    if(!esc_chx_atlas_peek(p->atlas,&av)){esc_chx_gl_invalidate(p);return ESC_CHX_STATE;}
    texture(p,0);
    if(!p->atlas_resident){g->TexImage2D(TEX,0,R8,(I)av.width,(I)av.height,0,RED,UBYTE,av.pixels);r.atlas_bytes=(size_t)av.width*av.height;p->atlas_resident=true;}
    else if(av.row_count){g->TexSubImage2D(TEX,0,0,(I)av.first_row,(I)av.width,(I)av.row_count,RED,UBYTE,av.pixels+(size_t)av.first_row*av.width);r.atlas_bytes=(size_t)av.width*av.row_count;}
    if(g->GetError()){esc_chx_gl_invalidate(p);return ESC_CHX_STATE;}
    /* No framebuffer writes before all uploads succeed. */
    g->UseProgram(p->program);g->Uniform2f(p->viewport,(F)b.w,(F)b.h);g->Uniform2f(p->cell,(F)p->cw,(F)p->ch);g->Uniform1ui(p->cols,b.cols);g->Uniform2ui(p->clock,(U)ms,(U)(ms>>32));g->Uniform1i(p->reduced,reduced?1:0);
    g->Viewport(0,0,(I)b.w,(I)b.h);g->Disable(0x0b44);g->Disable(0x0b71);g->Disable(0x0b90);g->Disable(0x0c11);g->Disable(0x0bd0);g->Disable(0x8c89);
    if(!p->gles){g->Disable(0x8db9);g->Disable(0x0bf2);}
    g->ColorMask(1,1,1,1);g->Enable(0x0be2);g->BlendEquation(0x8006);g->BlendFunc(1,0x0303);
    if(g->GetError()){esc_chx_gl_invalidate(p);return ESC_CHX_STATE;}
    g->ClearColor(b.clear[0],b.clear[1],b.clear[2],b.clear[3]);g->Clear(0x4000);
    for(I ink=0;ink<2;++ink){g->Uniform1i(p->ink,ink);g->DrawArraysInstanced(5,0,4,(I)b.cells);}
    if(g->GetError()){esc_chx_gl_invalidate(p);return ESC_CHX_STATE;}
    esc_chx_atlas_ack(p->atlas);if(stats)*stats=r;return ESC_CHX_OK;
}
