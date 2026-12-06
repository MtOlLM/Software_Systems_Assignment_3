#ifndef FREELIST_H
#define FREELIST_H

#include <stddef.h>

//1 turns on the expensive checks: 
// 1. poison freed memory to catch use-after-free
// 2. walk through the whole arena to catch double free after a merge and free a pointer not a header
//0 keeps only the cheap header state checks
#ifndef MEM_DEBUG
#define MEM_DEBUG 1
#endif

//value written into every byte of a free memory, a changed byte means use-after-free
#define FREE_POISON 0x67

//states stored in the header so sfree can tell an allocated block from a freed one
#define BLOCK_ALLOC 0x0A110C00
#define BLOCK_FREE  0x0F4EED00 //I've tried my best

typedef struct __common_header_t common_header_t;

struct __common_header_t {
    int size;                     // size of the memory block
    int state;                    // BLOCK_ALLOC or BLOCK_FREE
    common_header_t *next;   // pointer to the next node of the freelist 
};

//every function needs to know which freelist to work on will get a double pointer pointing to the head of that list 

//initialisation
void freelist_init(common_header_t **head, void *mem, size_t mem_size);

//allocate from the free list, returns the pointer to the header
//first_fit version
common_header_t *freelist_allocate_first(common_header_t **head, size_t size);
//best-fit version
common_header_t *freelist_allocate_best(common_header_t **head, size_t size);

//check if the block can merge with the next block, merge if so
void freelist_check_and_merge(common_header_t *block);

//insert the block to the free list, merge if possible
void freelist_insert_and_merge(common_header_t **head, common_header_t *block);
//add a block at the head of the free list
void freelist_insert(common_header_t **head, common_header_t *block);

//print the free list
void freelist_dump(common_header_t **head);

//utility functions
size_t freelist_free_mem_size(common_header_t **head);
//three separate functions will go through the list three times
//inefficient for long freelist
void freelist_stats(common_header_t **head, size_t* N, size_t* F, size_t* L);

#endif