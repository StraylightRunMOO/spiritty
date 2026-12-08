/* SPDX-License-Identifier: MIT */
#include "grid_glyph.h"
#include <string.h>
/* Up, right, down, left; 1 light, 2 heavy, 3 double. Dash count. */
static const uint8_t box[128][5] = {
    {0,1,0,1,0}, /* U+2500 */
    {0,2,0,2,0}, /* U+2501 */
    {1,0,1,0,0}, /* U+2502 */
    {2,0,2,0,0}, /* U+2503 */
    {0,1,0,1,3}, /* U+2504 */
    {0,2,0,2,3}, /* U+2505 */
    {1,0,1,0,3}, /* U+2506 */
    {2,0,2,0,3}, /* U+2507 */
    {0,1,0,1,4}, /* U+2508 */
    {0,2,0,2,4}, /* U+2509 */
    {1,0,1,0,4}, /* U+250A */
    {2,0,2,0,4}, /* U+250B */
    {0,1,1,0,0}, /* U+250C */
    {0,2,1,0,0}, /* U+250D */
    {0,1,2,0,0}, /* U+250E */
    {0,2,2,0,0}, /* U+250F */
    {0,0,1,1,0}, /* U+2510 */
    {0,0,1,2,0}, /* U+2511 */
    {0,0,2,1,0}, /* U+2512 */
    {0,0,2,2,0}, /* U+2513 */
    {1,1,0,0,0}, /* U+2514 */
    {1,2,0,0,0}, /* U+2515 */
    {2,1,0,0,0}, /* U+2516 */
    {2,2,0,0,0}, /* U+2517 */
    {1,0,0,1,0}, /* U+2518 */
    {1,0,0,2,0}, /* U+2519 */
    {2,0,0,1,0}, /* U+251A */
    {2,0,0,2,0}, /* U+251B */
    {1,1,1,0,0}, /* U+251C */
    {1,2,1,0,0}, /* U+251D */
    {2,1,1,0,0}, /* U+251E */
    {1,1,2,0,0}, /* U+251F */
    {2,1,2,0,0}, /* U+2520 */
    {2,2,1,0,0}, /* U+2521 */
    {1,2,2,0,0}, /* U+2522 */
    {2,2,2,0,0}, /* U+2523 */
    {1,0,1,1,0}, /* U+2524 */
    {1,0,1,2,0}, /* U+2525 */
    {2,0,1,1,0}, /* U+2526 */
    {1,0,2,1,0}, /* U+2527 */
    {2,0,2,1,0}, /* U+2528 */
    {2,0,1,2,0}, /* U+2529 */
    {1,0,2,2,0}, /* U+252A */
    {2,0,2,2,0}, /* U+252B */
    {0,1,1,1,0}, /* U+252C */
    {0,1,1,2,0}, /* U+252D */
    {0,2,1,1,0}, /* U+252E */
    {0,2,1,2,0}, /* U+252F */
    {0,1,2,1,0}, /* U+2530 */
    {0,1,2,2,0}, /* U+2531 */
    {0,2,2,1,0}, /* U+2532 */
    {0,2,2,2,0}, /* U+2533 */
    {1,1,0,1,0}, /* U+2534 */
    {1,1,0,2,0}, /* U+2535 */
    {1,2,0,1,0}, /* U+2536 */
    {1,2,0,2,0}, /* U+2537 */
    {2,1,0,1,0}, /* U+2538 */
    {2,1,0,2,0}, /* U+2539 */
    {2,2,0,1,0}, /* U+253A */
    {2,2,0,2,0}, /* U+253B */
    {1,1,1,1,0}, /* U+253C */
    {1,1,1,2,0}, /* U+253D */
    {1,2,1,1,0}, /* U+253E */
    {1,2,1,2,0}, /* U+253F */
    {2,1,1,1,0}, /* U+2540 */
    {1,1,2,1,0}, /* U+2541 */
    {2,1,2,1,0}, /* U+2542 */
    {2,1,1,2,0}, /* U+2543 */
    {2,2,1,1,0}, /* U+2544 */
    {1,1,2,2,0}, /* U+2545 */
    {1,2,2,1,0}, /* U+2546 */
    {2,2,1,2,0}, /* U+2547 */
    {1,2,2,2,0}, /* U+2548 */
    {2,1,2,2,0}, /* U+2549 */
    {2,2,2,1,0}, /* U+254A */
    {2,2,2,2,0}, /* U+254B */
    {0,1,0,1,2}, /* U+254C */
    {0,2,0,2,2}, /* U+254D */
    {1,0,1,0,2}, /* U+254E */
    {2,0,2,0,2}, /* U+254F */
    {0,3,0,3,0}, /* U+2550 */
    {3,0,3,0,0}, /* U+2551 */
    {0,3,1,0,0}, /* U+2552 */
    {0,1,3,0,0}, /* U+2553 */
    {0,3,3,0,0}, /* U+2554 */
    {0,0,1,3,0}, /* U+2555 */
    {0,0,3,1,0}, /* U+2556 */
    {0,0,3,3,0}, /* U+2557 */
    {1,3,0,0,0}, /* U+2558 */
    {3,1,0,0,0}, /* U+2559 */
    {3,3,0,0,0}, /* U+255A */
    {1,0,0,3,0}, /* U+255B */
    {3,0,0,1,0}, /* U+255C */
    {3,0,0,3,0}, /* U+255D */
    {1,3,1,0,0}, /* U+255E */
    {3,1,3,0,0}, /* U+255F */
    {3,3,3,0,0}, /* U+2560 */
    {1,0,1,3,0}, /* U+2561 */
    {3,0,3,1,0}, /* U+2562 */
    {3,0,3,3,0}, /* U+2563 */
    {0,3,1,3,0}, /* U+2564 */
    {0,1,3,1,0}, /* U+2565 */
    {0,3,3,3,0}, /* U+2566 */
    {1,3,0,3,0}, /* U+2567 */
    {3,1,0,1,0}, /* U+2568 */
    {3,3,0,3,0}, /* U+2569 */
    {1,3,1,3,0}, /* U+256A */
    {3,1,3,1,0}, /* U+256B */
    {3,3,3,3,0}, /* U+256C */
    {0,0,0,0,0}, /* U+256D */
    {0,0,0,0,0}, /* U+256E */
    {0,0,0,0,0}, /* U+256F */
    {0,0,0,0,0}, /* U+2570 */
    {0,0,0,0,0}, /* U+2571 */
    {0,0,0,0,0}, /* U+2572 */
    {0,0,0,0,0}, /* U+2573 */
    {0,0,0,1,0}, /* U+2574 */
    {1,0,0,0,0}, /* U+2575 */
    {0,1,0,0,0}, /* U+2576 */
    {0,0,1,0,0}, /* U+2577 */
    {0,0,0,2,0}, /* U+2578 */
    {2,0,0,0,0}, /* U+2579 */
    {0,2,0,0,0}, /* U+257A */
    {0,0,2,0,0}, /* U+257B */
    {0,2,0,1,0}, /* U+257C */
    {1,0,2,0,0}, /* U+257D */
    {0,1,0,2,0}, /* U+257E */
    {2,0,1,0,0}, /* U+257F */
};
bool esc_grid_glyph_supported(uint32_t cp) {
    if (cp >= 0xe0b0u && cp <= 0xe0b3u) return true;
    if ((cp>=0x2580u&&cp<=0x259fu)||(cp>=0x2800u&&cp<=0x28ffu)) return true;
    if(cp<0x2500u||cp>0x257fu)return false;
    return true;
}
/* All coordinates are eighths of a pixel; sample centers are odd. */
static bool band(int p,int center,int thick,int type) {
    int d=p-center;if(d<0)d=-d;
    if(type==3) {d-=thick;if(d<0)d=-d;return d*2<thick;}
    return d*2<(type==2?thick*2:thick);
}
/* Orthogonal single/double intersections in a central 3x3 lane grid.
 * Corners connect outer-to-outer and inner-to-inner; at a T the branch
 * connects to the nearest trunk lane, while the far lane stays continuous. */
static bool line_h(int x,int y,int a,int b,int center,int t){
    int lo=a<b?a:b,hi=a>b?a:b;
    return x>=lo-t/2 && x<hi+t/2 && band(y,center,t,1);
}
static bool line_v(int x,int y,int a,int b,int center,int t){
    return line_h(y,x,a,b,center,t);
}
static bool sample_double(const uint8_t *d,int x,int y,int w,int h,int t){
    int cx=w/2,cy=h/2,active=(d[0]!=0)+(d[1]!=0)+(d[2]!=0)+(d[3]!=0);
    bool vertical=d[0]&&d[2],horizontal=d[1]&&d[3];
    if(active==2 && !vertical && !horizontal){
        /* Normalize to the down/right corner. */
        if(d[0])y=h-y;
        if(d[3])x=w-x;
        unsigned v=d[0]?d[0]:d[2],u=d[1]?d[1]:d[3];
        if(v==3&&u==3)
            return line_h(x,y,cx-t,w,cy-t,t)||line_v(x,y,cy-t,h,cx-t,t)||
                   line_h(x,y,cx+t,w,cy+t,t)||line_v(x,y,cy+t,h,cx+t,t);
        if(v==3)return line_h(x,y,cx-t,w,cy,t)||line_v(x,y,cy,h,cx-t,t)||line_v(x,y,cy,h,cx+t,t);
        return line_v(x,y,cy-t,h,cx,t)||line_h(x,y,cx,w,cy-t,t)||line_h(x,y,cx,w,cy+t,t);
    }
    if(active==3){
        /* Normalize to vertical trunk + right branch. */
        if(horizontal){int tmp=x;x=y;y=tmp;tmp=w;w=h;h=tmp;cx=w/2;cy=h/2;}
        unsigned trunk=horizontal?d[1]:d[0];
        unsigned branch=horizontal?(d[0]?d[0]:d[2]):(d[1]?d[1]:d[3]);
        if(horizontal?d[0]!=0:d[3]!=0)x=w-x;
        if(trunk==3){
            bool far=band(x,cx-t,t,1);
            if(branch==3)return far||(band(x,cx+t,t,1)&&(y<cy-t+t/2||y>=cy+t-t/2))||
                line_h(x,y,cx+t,w,cy-t,t)||line_h(x,y,cx+t,w,cy+t,t);
            return far||band(x,cx+t,t,1)||line_h(x,y,cx+t,w,cy,t);
        }
        return band(x,cx,t,1)||line_h(x,y,cx,w,cy-t,t)||line_h(x,y,cx,w,cy+t,t);
    }
    /* Straight pair or four-way crossing. */
    return (vertical&&band(x,cx,t,d[0]))||(horizontal&&band(y,cy,t,d[1]));
}
static bool sample_curve(uint32_t cp,int x,int y,int w,int h,int t){
    if(cp>=0x2571u){
        double cross=(double)x*h-(double)y*w;
        double anti=(double)x*h+(double)y*w-(double)w*h;
        double radius2=(double)t*t*((double)w*w+(double)h*h)*0.25;
        return (cp!=0x2571u&&cross*cross<=radius2)||(cp!=0x2572u&&anti*anti<=radius2);
    }
    if(cp==0x256eu||cp==0x256fu)x=w-x;
    if(cp==0x256fu||cp==0x2570u)y=h-y;
    int cx=w/2,cy=h/2;
    if(x<cx-t/2||y<cy-t/2)return false;
    /* At the shared edge use the identical straight stroke, so adjoining
     * rectangular and rounded segments have the same edge coverage. */
    if(x>=w-8)return band(y,cy,t,1);
    if(y>=h-8)return band(x,cx,t,1);
    double nx=2.0*(double)(w-x)/w,ny=2.0*(double)(h-y)/h;
    double q=nx*nx+ny*ny-1.0;
    double gx=4.0*nx/w,gy=4.0*ny/h;
    return q*q<=(double)t*t*0.25*(gx*gx+gy*gy);
}
static bool sample_box(const uint8_t *d,int x,int y,int w,int h,int t) {
    int cx=w/2,cy=h/2;
    if(d[0]==3||d[1]==3||d[2]==3||d[3]==3)return sample_double(d,x,y,w,h,t);
    if(d[4]) {
        bool horizontal=d[1]!=0;int along=horizontal?x:y,len=horizontal?w:h;
        int phase=(along*d[4])%len;
        return phase>=len/8&&phase<len-len/8&&band(horizontal?y:x,horizontal?cy:cx,t,horizontal?d[1]:d[0]);
    }
    /* Slight overlap at the center fills mixed-weight junctions. Straight
     * double strokes use the same lane separation across adjacent cells. */
    int over=t/2;
    return (d[0]&&y<cy+over&&band(x,cx,t,d[0])) ||
           (d[1]&&x>=cx-over&&band(y,cy,t,d[1])) ||
           (d[2]&&y>=cy-over&&band(x,cx,t,d[2])) ||
           (d[3]&&x<cx+over&&band(y,cy,t,d[3]));
}
static bool sample_block(uint32_t cp,int x,int y,int w,int h) {
    if(cp==0x2580u)return y<h/2;
    if(cp<=0x2588u)return y*8>=h*(int)(0x2588u-cp);
    if(cp<=0x258fu)return x*8<w*(int)(0x2590u-cp);
    if(cp==0x2590u)return x>=w/2;
    if(cp==0x2594u)return y*8<h;
    if(cp==0x2595u)return x*8>=w*7;
    /* quadrant bits UL, UR, LL, LR */
    static const uint8_t quadrants[]={4,8,1,13,9,7,11,2,6,14};
    unsigned q=(x>=w/2?1u:0u)+(y>=h/2?2u:0u);
    return (quadrants[cp-0x2596u]&(1u<<q))!=0;
}
static bool sample_braille(uint32_t cp,int x,int y,int w,int h) {
    static const unsigned bits[2][4]={{0,1,2,6},{3,4,5,7}};
    unsigned col=(unsigned)(x*2/w),row=(unsigned)(y*4/h);
    if(!((cp-0x2800u)&(1u<<bits[col][row])))return false;
    /* Elliptical dot, radius 0.34 of a subcell dimension. */
    int dx=x*4-(int)(2u*col+1u)*w;
    int dy=y*8-(int)(2u*row+1u)*h;
    double nx=(double)dx/(double)w,ny=(double)dy/(double)h;
    return nx*nx+ny*ny<=0.4624;
}
/* Powerline solid triangles and thin chevrons. Coordinates are cell-local
 * eighth-pixels; the diagonal reaches the cell corners, not font ascent.
 * Products fit int32_t for the rasterizer's <=1024px dimensions.
 * Mirror horizontally for left-pointing separators. */
static bool sample_powerline(uint32_t cp, int x, int y, int w, int h, int t) {
    if (cp >= 0xe0b2u) x = w - x;
    int dy = 2*y - h;
    if (dy < 0) dy = -dy;
    const int edge = (h - dy)*w;
    const int pos = x*h;
    if ((cp & 1u) == 0u) return pos <= edge;
    const int distance = pos - edge;
    const int thickness = t*h;
    return distance >= -thickness && distance <= 0;
}
bool esc_grid_glyph_raster(uint32_t cp,unsigned w,unsigned h,uint8_t *dst,size_t stride,size_t cap) {
    if(!esc_grid_glyph_supported(cp)||!dst||!w||!h||w>1024u||h>1024u||stride<w||
       cap<w||(h>1u&&stride>(cap-w)/(h-1u)))return false;
    int W=(int)w*8,H=(int)h*8,t=(int)(w<h?w:h)*8/9;if(t<8)t=8;
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        if(cp>=0x2591u&&cp<=0x2593u){dst[y*stride+x]=(uint8_t)((cp-0x2590u)*64u);continue;}
        unsigned hits=0;
        for(int sy=1;sy<8;sy+=2)for(int sx=1;sx<8;sx+=2){
            int px=(int)x*8+sx,py=(int)y*8+sy;
            bool on=cp>=0xe0b0u?sample_powerline(cp,px,py,W,H,t):cp>=0x2800u?sample_braille(cp,px,py,W,H):cp>=0x2580u?sample_block(cp,px,py,W,H):(cp>=0x256du&&cp<=0x2573u)?sample_curve(cp,px,py,W,H,t):sample_box(box[cp-0x2500u],px,py,W,H,t);
            hits+=(unsigned)on;
        }
        dst[y*stride+x]=(uint8_t)((hits*255u+8u)/16u);
    }
    return true;
}
