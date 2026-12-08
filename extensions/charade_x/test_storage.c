/* SPDX-License-Identifier: MIT */
#include "../../src/text_storage.h"
#include <stdio.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
    enum {ROWS=80,COLS=240};esc_text_storage rows[ROWS]={{0}},packed={0};size_t bytes=0;
    for(unsigned r=0;r<ROWS;++r){
        for(unsigned i=0;i<COLS;++i){CHECK(esc_text_storage_reserve(&rows[r],i+1u,COLS*16u));rows[r].data[i].grid_x=(float)i;rows[r].count++;}
        CHECK(rows[r].count==COLS);bytes+=rows[r].capacity*sizeof *rows[r].data;
        CHECK(!esc_text_storage_reserve(&rows[r],COLS*16u+1u,COLS*16u));
        for(unsigned i=0;i<COLS;++i)CHECK(rows[r].data[i].grid_x==(float)i);
    }
    CHECK(esc_text_storage_reserve(&packed,ROWS*COLS,ROWS*COLS*16u));bytes+=packed.capacity*sizeof *packed.data;
    printf("240x80 one-instance-per-cell reserved payload: %zu bytes; old %zu bytes; reduction %.2fx\n",bytes,(size_t)ROWS*COLS*32u*sizeof *packed.data,(double)((size_t)ROWS*COLS*32u*sizeof *packed.data)/(double)bytes);
    for(unsigned r=0;r<ROWS;++r)esc_text_storage_destroy(rows+r);
    esc_text_storage_destroy(&packed);
    CHECK(!esc_text_storage_reserve(&packed,1,SIZE_MAX));
    CHECK(!esc_text_storage_reserve(&packed,1,0));
    puts("packed row storage: passed");return 0;
}
