/* SPDX-License-Identifier: MIT */
#include "escapade/escapade_chx_gl.h"
#ifdef ESC_CHX_TEST_REAL_FONT
#include "escapade/escapade_chx_font.h"
#endif
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
#define OK(x) CHECK((x)==ESC_CHX_OK)
#define W 96
#define H 72
#define N (W*H*4)
typedef void *P;typedef unsigned U;typedef int I;
static void *lib;
static void *(*getproc)(const char *);
static void *loader(const char *name){return getproc(name);}
#define FN(ret,name,args,source) ret (*name) args; do{void *v=source;CHECK(v);_Static_assert(sizeof name==sizeof v,"loader ABI");memcpy(&name,&v,sizeof v);}while(0)
#define EGL(ret,name,args) FN(ret,name,args,dlsym(lib,#name))
#define GL(ret,name,args) FN(ret,name,args,loader(#name))
static uint8_t mask[16*12],pixels[N];static float gpu[N];
static bool glyph(void *ctx,const char *s,size_t n,uint8_t cols,uint16_t attrs,esc_chx_mask *out){(void)ctx;(void)s;(void)n;(void)attrs;unsigned w=8u*cols;for(unsigned y=0;y<12;++y)for(unsigned x=0;x<w;++x)mask[y*w+x]=(uint8_t)(((x+3*y)*29u)%256u);*out=(esc_chx_mask){mask,w,12,w,12u*w};return true;}
static void feed(esc_chx *s,const char *dir,unsigned seq){char path[4096];int n=snprintf(path,sizeof path,"%s/wire%u.bin",dir,seq);CHECK(n>0&&(size_t)n<sizeof path);FILE *f=fopen(path,"rb");CHECK(f);uint8_t wire[8192];size_t len=fread(wire,1,sizeof wire,f),used=0;CHECK(!ferror(f)&&feof(f)&&!fclose(f));OK(esc_chx_feed(s,wire,len,&used));CHECK(used==len);}
static float clamp(float x){return x<0?0:x>1?1:x;}
static int to_byte(float x){CHECK(isfinite(x));return (int)floorf(clamp(x)*255.0f+0.5f);}
static void compare(esc_chx *s,esc_chx_paint_config *pc,uint64_t ms,bool reduced,void (*read)(I,I,I,I,U,U,void *)){
    esc_chx_rect r;OK(esc_chx_render(s,pc,ms,reduced,true,pixels,W*4,sizeof pixels,&r));read(0,0,W,H,0x1908,0x1406,gpu);
    unsigned maxerr=0;for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x){size_t j=4u*((H-1u-y)*W+x),i=4u*(y*W+x);float a=gpu[j+3];for(unsigned k=0;k<4;++k){float v=k==3?a:clamp(gpu[j+k]/fmaxf(a,1e-20f));if(k<3)v=v<=0.0031308f?12.92f*v:1.055f*powf(v,1.0f/2.4f)-0.055f;unsigned e=(unsigned)abs(to_byte(v)-(int)pixels[i+k]);if(e>maxerr)maxerr=e;}}
    printf("oracle max channel error: %u LSB\n",maxerr);CHECK(maxerr<=1);
}
static void run(const char *dir,bool es){
    EGL(P,eglGetPlatformDisplay,(U,P,const I *));EGL(U,eglInitialize,(P,I *,I *));EGL(U,eglBindAPI,(U));EGL(U,eglChooseConfig,(P,const I *,P *,I,I *));EGL(P,eglCreatePbufferSurface,(P,P,const I *));EGL(P,eglCreateContext,(P,P,P,const I *));EGL(U,eglMakeCurrent,(P,P,P,P));EGL(U,eglDestroyContext,(P,P));EGL(U,eglDestroySurface,(P,P));EGL(U,eglTerminate,(P));
    P d=eglGetPlatformDisplay(0x31dd,NULL,NULL);CHECK(d&&eglInitialize(d,NULL,NULL)&&eglBindAPI(es?0x30a0:0x30a2));
    I cfgattr[]={0x3033,1,0x3040,es?0x40:8,0x3024,8,0x3023,8,0x3022,8,0x3021,8,0x3038};P c=NULL;I n=0;CHECK(eglChooseConfig(d,cfgattr,&c,1,&n)&&n);
    const I surfattr[]={0x3057,W,0x3056,H,0x3038},glattr[]={0x3098,3,0x30fb,3,0x30fd,1,0x3038},esattr[]={0x3098,3,0x3038};P surf=eglCreatePbufferSurface(d,c,surfattr),ctx=eglCreateContext(d,c,NULL,es?esattr:glattr);CHECK(surf&&ctx&&eglMakeCurrent(d,surf,surf,ctx));
    GL(const unsigned char *,glGetString,(U));printf("%s %s\n",es?"GLES":"GL",glGetString(0x1f02));
    GL(void,glGenTextures,(I,U *));GL(void,glBindTexture,(U,U));GL(void,glTexImage2D,(U,I,I,I,I,I,U,U,const void *));GL(void,glGenFramebuffers,(I,U *));GL(void,glBindFramebuffer,(U,U));GL(void,glFramebufferTexture2D,(U,U,U,U,I));GL(U,glCheckFramebufferStatus,(U));GL(void,glReadPixels,(I,I,I,I,U,U,void *));GL(U,glGetError,(void));GL(void,glEnable,(U));GL(void,glDeleteTextures,(I,const U *));GL(void,glDeleteFramebuffers,(I,const U *));
    U tex=0,fbo=0;glGenTextures(1,&tex);glBindTexture(0x0de1,tex);glTexImage2D(0x0de1,0,0x8814,W,H,0,0x1908,0x1406,NULL);glGenFramebuffers(1,&fbo);glBindFramebuffer(0x8d40,fbo);glFramebufferTexture2D(0x8d40,0x8ce0,0x0de1,tex,0);CHECK(glCheckFramebufferStatus(0x8d40)==0x8cd5&&!glGetError());
    esc_chx_config cfg={ESC_CHX_P5,72,8192,16,4,4,1024,12,6,16,W*H,4096};uint8_t hello[32];esc_chx *s=NULL;OK(esc_chx_offer(&cfg,hello));OK(esc_chx_create(&cfg,hello,ESC_CHX_MODE_BINARY,&s));feed(s,dir,1);
    esc_chx_atlas_config ac={128,64,8,12,64,16,glyph,NULL};
#ifdef ESC_CHX_TEST_REAL_FONT
    esc_chx_font *font=esc_chx_font_create(NULL,8,12,256);CHECK(font);ac.source=esc_chx_font_mask;ac.ctx=font;
#endif
    esc_chx_atlas *a=esc_chx_atlas_create(&ac);CHECK(a);char log[2048];esc_chx_gl *p=esc_chx_gl_create(s,a,8,12,loader,es,log,sizeof log);if(!p)fprintf(stderr,"presenter: %s\n",log);CHECK(p);
    esc_chx_paint_config pc={8,12,{240,240,240},{12,18,26},esc_chx_atlas_mask,a,1};esc_chx_gl_stats st;
    const uint64_t ms[]={0,393,1301,UINT64_MAX-12345u};
    for(unsigned i=0;i<4;++i){OK(esc_chx_gl_draw(p,pc.fg,pc.bg,ms[i],i==2,&st));if(!i)CHECK(st.full&&st.instance_bytes==72*16&&st.style_bytes==8*80&&st.paint_bytes==3*128&&st.atlas_bytes==128*64);else CHECK(!st.full&&!st.instance_bytes&&!st.style_bytes&&!st.paint_bytes&&!st.atlas_bytes);compare(s,&pc,ms[i],i==2,glReadPixels);CHECK(!glGetError());}
    feed(s,dir,2);OK(esc_chx_gl_draw(p,pc.fg,pc.bg,393,false,&st));CHECK(!st.full&&st.instance_bytes==16&&st.instance_uploads==1&&st.style_bytes==9*80&&!st.paint_bytes&&!st.atlas_bytes);compare(s,&pc,393,false,glReadPixels);
    feed(s,dir,5);OK(esc_chx_gl_draw(p,pc.fg,pc.bg,393,false,&st));CHECK(!st.full&&st.instance_bytes==16&&st.instance_uploads==1&&st.style_bytes==80&&!st.paint_bytes&&st.atlas_bytes==128*12);compare(s,&pc,393,false,glReadPixels);
    /* Deliberately inject an error before submission. No draw may occur. */
    glEnable(0xffffffffu);CHECK(esc_chx_gl_draw(p,pc.fg,pc.bg,393,false,&st)==ESC_CHX_STATE);compare(s,&pc,393,false,glReadPixels);
    OK(esc_chx_gl_draw(p,pc.fg,pc.bg,393,false,&st));CHECK(st.full&&st.instance_bytes==72*16&&st.atlas_bytes==128*64);compare(s,&pc,393,false,glReadPixels);
    CHECK(esc_chx_atlas_reset(a));++pc.font_generation;OK(esc_chx_gl_draw(p,pc.fg,pc.bg,393,false,&st));CHECK(st.full&&st.atlas_bytes==128*64);compare(s,&pc,393,false,glReadPixels);
    feed(s,dir,4);CHECK(esc_chx_gl_draw(p,pc.fg,pc.bg,0,false,&st)==ESC_CHX_UNSUPPORTED);CHECK(!glGetError());
    esc_chx_gl_destroy(p);esc_chx_atlas_destroy(a);esc_chx_destroy(s);
#ifdef ESC_CHX_TEST_REAL_FONT
    esc_chx_font_destroy(font);
#endif
    glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&tex);CHECK(eglMakeCurrent(d,NULL,NULL,NULL)&&eglDestroyContext(d,ctx)&&eglDestroySurface(d,surf)&&eglTerminate(d));
}
int main(int argc,char **argv){CHECK(argc==2);lib=dlopen("libEGL.so.1",RTLD_NOW|RTLD_LOCAL);CHECK(lib);void *v=dlsym(lib,"eglGetProcAddress");CHECK(v);_Static_assert(sizeof getproc==sizeof v,"EGL loader ABI");memcpy(&getproc,&v,sizeof v);run(argv[1],false);run(argv[1],true);CHECK(!dlclose(lib));return 0;}
