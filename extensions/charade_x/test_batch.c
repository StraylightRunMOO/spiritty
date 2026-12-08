#include "../../src/renderer_batch.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"%d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
    esc_cell cell={0};esc_cell_batch b={.cells=&cell,.cols=1,.rows=1,.cell_count=1};
    CHECK(esc_renderer_batch_valid(&b,32,76));
    CHECK(!esc_renderer_batch_valid(NULL,32,76));
    b.cells=NULL;CHECK(!esc_renderer_batch_valid(&b,32,76));b.cells=&cell;
    b.cols=2;CHECK(!esc_renderer_batch_valid(&b,32,76));
    b.cols=-1;CHECK(!esc_renderer_batch_valid(&b,32,76));
    b.cols=0;CHECK(!esc_renderer_batch_valid(&b,32,76));
    b.cols=INT_MAX;b.rows=INT_MAX;b.cell_count=(size_t)b.cols*(size_t)b.rows;
    CHECK(!esc_renderer_batch_valid(&b,32,76));
    b.cols=1;b.rows=1;b.cell_count=1;
    CHECK(!esc_renderer_batch_valid(&b,SIZE_MAX,76));CHECK(!esc_renderer_batch_valid(&b,32,SIZE_MAX));
    puts("renderer batch arithmetic and invalid descriptors passed");return 0;
}
