/* SPDX-License-Identifier: MIT */
#ifndef ESC_TEXT_STORAGE_H
#define ESC_TEXT_STORAGE_H
#include "text.h"
#include <stdlib.h>
/* Internal growable packed array. Count is always <= capacity <= limit on
 * successful reserve. realloc failure leaves the old allocation intact. */
typedef struct {esc_text_instance *data;size_t count,capacity;} esc_text_storage;
static inline bool esc_text_storage_reserve(esc_text_storage *s,size_t need,size_t limit){
    if(need>limit||limit>SIZE_MAX/sizeof *s->data)return false;
    if(need<=s->capacity)return true;
    size_t cap=s->capacity?s->capacity:8u;
    if(cap>limit)cap=limit;
    while(cap<need){size_t inc=cap/2u+1u;cap=inc>limit-cap?limit:cap+inc;}
    esc_text_instance *p=realloc(s->data,cap*sizeof *p);if(!p)return false;
    s->data=p;s->capacity=cap;return true;
}
static inline void esc_text_storage_destroy(esc_text_storage *s){free(s->data);*s=(esc_text_storage){0};}
#endif
