#define KB_TEXT_SHAPE_IMPLEMENTATION
#include "kb_text_shape.h"
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv){
 if(argc!=2)return 1;
 kbts_shape_context *ctx=kbts_CreateShapeContext(0,0); if(!ctx)return 2;
 if(!kbts_ShapePushFontFromFile(ctx,argv[1],0)){kbts_DestroyShapeContext(ctx);return 3;}
 const char *texts[]={"office", "e\xcc\x81", "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85"};
 for(size_t i=0;i<sizeof texts/sizeof texts[0];++i){
  kbts_ShapeBegin(ctx,KBTS_DIRECTION_DONT_KNOW,KBTS_LANGUAGE_DONT_KNOW);
  kbts_ShapeUtf8(ctx,texts[i],(int)strlen(texts[i]),KBTS_USER_ID_GENERATION_MODE_CODEPOINT_INDEX);
  kbts_ShapeEnd(ctx); kbts_run run; unsigned count=0;
  while(kbts_ShapeRun(ctx,&run)){kbts_glyph *g;while(kbts_GlyphIteratorNext(&run.Glyphs,&g)){++count;printf(" %d",g->Id);}}
  printf(" : %u glyphs\n",count);if(!count){kbts_DestroyShapeContext(ctx);return 4;}
 }
 kbts_DestroyShapeContext(ctx); return 0;
}
