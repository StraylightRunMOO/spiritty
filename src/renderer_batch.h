/* SPDX-License-Identifier: MIT */
#ifndef ESC_RENDERER_BATCH_H
#define ESC_RENDERER_BATCH_H
#include "escapade/escapade_renderer.h"
#include <limits.h>
/* All consumers iterate rows*cols, not an untrusted count independently.
 * Limits cover background packing and the current maximum 16 text instances
 * per cell, including signed GLsizei / GLsizeiptr conversion. The caller
 * still guarantees that cells actually points to cell_count live objects. */
static inline bool esc_renderer_batch_valid(const esc_cell_batch *b,size_t bg_item,size_t text_item){
    if(!b||!b->cells||b->cols<=0||b->rows<=0||!bg_item||!text_item)return false;
    size_t w=(size_t)b->cols,h=(size_t)b->rows;
    if(h>SIZE_MAX/w)return false;
    size_t n=w*h;
    return b->cell_count==n&&n<=SIZE_MAX/sizeof(esc_cell)&&n<=(size_t)INT_MAX/16u&&
        n<=(size_t)PTRDIFF_MAX/bg_item&&n<=(size_t)PTRDIFF_MAX/text_item/16u;
}
#endif
