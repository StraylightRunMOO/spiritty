#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc,char **argv){if(argc!=2)return 1; FILE *f=fopen(argv[1],"rb");if(!f)return 2; if(fseek(f,0,SEEK_END)){fclose(f);return 3;}long n=ftell(f);if(n<=0||fseek(f,0,SEEK_SET)){fclose(f);return 3;}unsigned char *p=malloc((size_t)n); if(!p){fclose(f);return 4;}if(fread(p,1,(size_t)n,f)!=(size_t)n){free(p);fclose(f);return 5;}fclose(f);stbtt_fontinfo font; if(!stbtt_InitFont(&font,p,0)){free(p);return 6;}int w,h,x,y;float s=stbtt_ScaleForMappingEmToPixels(&font,14);unsigned char *b=stbtt_GetCodepointBitmap(&font,s,s,'A',&w,&h,&x,&y);int ok=b&&w>0&&h>0;printf("A: %dx%d\n",w,h);stbtt_FreeBitmap(b,NULL);free(p);return !ok;}
