#include "allocator.h"
#include "freelist.h"
#include <stdio.h>
#include <string.h>

// each zone has its own arena and its own freelist
// these can only be accessed in this file
static void *arena[ZONE_NUM] = {NULL, NULL, NULL};
static common_header_t *zone_head[ZONE_NUM] = {NULL, NULL, NULL};

#if ZONES
static const size_t zone_size[ZONE_NUM] = {TINY_SIZE, SMALL_SIZE, MEDIUM_SIZE};
#else
// single heap: equivalent to only one zone and it gets all the memory
static const size_t zone_size[ZONE_NUM] = {0, 0, MEM_SIZE};
#endif

static const char *zone_name[ZONE_NUM] = {"TINY", "SMALL", "MEDIUM"};

// how many errors of each kind have been detected
static size_t error_count[ERR_NUM] = {0, 0, 0};

static int pick_zone(size_t required)
{
    // single heap case
    if (!ZONES)
        return MEDIUM;

    if (required <= TINY_MAX)
        return TINY;
    if (required <= SMALL_MAX)
        return SMALL;
    return MEDIUM;
}

// find which zone an address belongs to, -1 if it is in none of them
// char pointer is used for arithmetic convenience
static int find_zone(void *addr)
{
    for (int z = 0; z < ZONE_NUM; z++)
    {
        if (arena[z] != NULL)
        {
            char *start = (char *)arena[z];
            char *end = start + zone_size[z];

            // the actual end is the address right before end
            if ((char *)addr >= start && (char *)addr < end)
            {
                return z;
            }
        }
    }
    return -1;
}

// find the block in a certain zone containing the addr
// NULL if not found
static common_header_t *find_block(int zone, void *addr)
{
    char *current = (char *)arena[zone];
    char *end = current + zone_size[zone];

    while (current < end)
    {
        common_header_t *block = (common_header_t *)current;

        // corrupted arena detection
        if ((size_t)(end - current) < sizeof(common_header_t) || block->size < 0 ||
            (size_t)block->size > (size_t)(end - current) - sizeof(common_header_t))
        {
            printf("[allocator] %s arena corrupted at %p\n", zone_name[zone], (void *)block);
            return NULL;
        }

        char *next = current + sizeof(common_header_t) + block->size;
        if ((char *)addr >= current && (char *)addr < next)
        {
            return block;
        }
        current = next;
    }
    return NULL;
}

#if MEM_DEBUG
// check that every byte of a free block payload still holds the poison
// returns the offset of the first changed byte, -1 if the block is untouched
static int poison_broken_at(common_header_t *block)
{
    char *payload = (char *)block + sizeof(common_header_t);

    for (int i = 0; i < block->size; i++)
    {
        if (*(payload + i) != FREE_POISON)
            return i;
    }
    return -1;
}

// poison the block payload
static void poison(common_header_t *block)
{
    char *start = (char *)block + sizeof(common_header_t);
    for (int i = 0; i < block->size; i++)
    {
        *(start + i) = FREE_POISON;
    }
}
#endif

void *get_mem_block(void *addr, size_t mem_size)
{
    void *h_ptr = mmap(
        addr,
        mem_size,
        PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS,
        -1,
        0);

    if (h_ptr == MAP_FAILED)
    {
        return NULL;
    }
    return h_ptr;
}

void *smalloc(size_t num_bytes)
{
    // reject zero-sized and oversized requests
    if (num_bytes == 0 || num_bytes > MEM_SIZE)
    {
        return NULL;
    }

    int zone = pick_zone(num_bytes + sizeof(common_header_t));
    common_header_t *block = NULL;

    // try the current zone, escalate to the next zone theres no enough space
    while (zone < ZONE_NUM && block == NULL)
    {
        // create the arena if havent yet
        if (arena[zone] == NULL)
        {
            arena[zone] = get_mem_block(NULL, zone_size[zone]);
            if (arena[zone] == NULL)
            {
                zone++;
                continue;
            }
            freelist_init(&zone_head[zone], arena[zone], zone_size[zone]);
#if MEM_DEBUG
            poison(zone_head[zone]);
#endif
        }

        if (FIT_TYPE)
            block = freelist_allocate_best(&zone_head[zone], num_bytes);
        else
            block = freelist_allocate_first(&zone_head[zone], num_bytes);

        zone++;
    }

    // if no zone can satisfy the size
    if (block == NULL)
    {
        return NULL;
    }

#if MEM_DEBUG
    // the block is free up to this point, so any byte without the poison is written after a free
    int offset = poison_broken_at(block);
    if (offset >= 0)
    {
        error_count[ERR_USE_AFTER_FREE]++;
        printf("[smalloc] USE AFTER FREE: freed memory at %p (byte %d of the block at %p) was written before being allocated again\n",
               (char *)block + sizeof(common_header_t) + offset, offset, (char *)block + sizeof(common_header_t));
    }
#endif

    // cast the block pointer first to char *
    // because the pointer arithmatics of char pointer add 1 byte after +1
    // sizeof() returns the size in bytes
    return (void *)((char *)block + sizeof(common_header_t));
}

void sfree(void *mem_ptr)
{
    if (mem_ptr == NULL)
    {
        return;
    }

    common_header_t *header = (common_header_t *)((char *)mem_ptr - sizeof(common_header_t));

    int zone = find_zone(header);

    // not a pointer inside the arenas
    if (zone < 0)
    {
        error_count[ERR_INVALID_FREE]++;
        printf("[sfree] INVALID FREE: %p was not returned by smalloc\n", mem_ptr);
        return;
    }

#if MEM_DEBUG
    // the walk finds the real block around the pointer even when the header state is stale
    common_header_t *block = find_block(zone, header);

    // simply a freed block
    if (block == header && header->state == BLOCK_FREE)
    {
        error_count[ERR_DOUBLE_FREE]++;
        printf("[sfree] DOUBLE FREE: %p is already free\n", mem_ptr);
        return;
    }
    // the header was merged into a neighbouring free block
    if (block != NULL && block != header && block->state == BLOCK_FREE)
    {
        error_count[ERR_DOUBLE_FREE]++;
        printf("[sfree] DOUBLE FREE: %p is already free (merged into the free block at %p)\n",
               mem_ptr, (void *)((char *)block + sizeof(common_header_t)));
        return;
    }
    if (block != header || header->state != BLOCK_ALLOC)
    {
        error_count[ERR_INVALID_FREE]++;
        printf("[sfree] INVALID FREE: %p is not the start of an allocated block\n", mem_ptr);
        return;
    }

    // poison before inserting: merging only reads and poisons headers
    poison(header);
#else
    // cheap version: only trust the state in the header
    if (header->state == BLOCK_FREE)
    {
        error_count[ERR_DOUBLE_FREE]++;
        printf("[sfree] DOUBLE FREE: %p is already free\n", mem_ptr);
        return;
    }
    if (header->state != BLOCK_ALLOC)
    {
        error_count[ERR_INVALID_FREE]++;
        printf("[sfree] INVALID FREE: %p is not the start of an allocated block\n", mem_ptr);
        return;
    }
#endif

    if (MERGE)
        freelist_insert_and_merge(&zone_head[zone], header);
    else
        freelist_insert(&zone_head[zone], header);
}

void allocator_list_dump()
{
    for (int i = 0; i < ZONE_NUM; i++)
    {
        if (arena[i] != NULL)
        {
            // the single heap prints the plain list
            if (ZONES)
                printf("%s: ", zone_name[i]);
            freelist_dump(&zone_head[i]);
        }
    }
}

size_t allocator_free_mem_size()
{
    size_t total = 0;

    for (int i = 0; i < ZONE_NUM; i++)
    {
        total += freelist_free_mem_size(&zone_head[i]);
    }
    return total;
}

void allocator_stats(size_t *N, size_t *F, size_t *L)
{
    size_t n = 0;
    size_t f = 0;
    size_t l = 0;

    for (int i = 0; i < ZONE_NUM; i++)
    {
        size_t ni, fi, li;
        freelist_stats(&zone_head[i], &ni, &fi, &li);

        n += ni;
        f += fi;
        if (li > l)
            l = li;
    }

    *N = n;
    *F = f;
    *L = l;
}

void allocator_zone_stats(int zone, size_t *N, size_t *F, size_t *L)
{
    freelist_stats(&zone_head[zone], N, F, L);
}

size_t allocator_req_mem(size_t payload_size)
{
    // oversized payload: larger than the biggest zone
    if (payload_size > zone_size[MEDIUM] - sizeof(common_header_t))
    {
        return -1;
    }
    return payload_size + sizeof(common_header_t);
}

size_t allocator_check_leaks(size_t *bytes)
{
    size_t count = 0;
    size_t total = 0;

    for (int i = 0; i < ZONE_NUM; i++)
    {
        if (arena[i] == NULL)
            continue;

        char *current = (char *)arena[i];
        char *end = current + zone_size[i];

        while (current < end)
        {
            common_header_t *block = (common_header_t *)current;

            // find_block reports the corruption, stop walking this zone
            if (find_block(i, block) != block)
                break;

            if (block->state == BLOCK_ALLOC)
            {
                if (count == 0)
                    printf("Memory leaks:\n");
                printf("\t%s: %d bytes at %p\n", zone_name[i], block->size,
                       (void *)(current + sizeof(common_header_t)));
                count++;
                total += (size_t)block->size;
            }
            current += sizeof(common_header_t) + block->size;
        }
    }

    if (count > 0)
        printf("\t%zu block(s), %zu bytes still allocated\n", count, total);

    if (bytes != NULL)
        *bytes = total;
    return count;
}

size_t allocator_check_uaf()
{
    size_t unpoisoned = 0;

#if MEM_DEBUG
    for (int z = 0; z < ZONE_NUM; z++)
    {
        common_header_t *current = zone_head[z];

        while (current != NULL)
        {
            int offset = poison_broken_at(current);
            if (offset >= 0)
            {
                unpoisoned++;
                error_count[ERR_USE_AFTER_FREE]++;
                printf("[allocator] USE AFTER FREE: freed memory at %p (byte %d of the free block at %p) was written\n",
                       (char *)current + sizeof(common_header_t) + offset, offset,
                       (char *)current + sizeof(common_header_t));
                // poison again so the same write is not reported twice
                poison(current);
            }
            current = current->next;
        }
    }
#endif

    return unpoisoned;
}

size_t allocator_error_count(int err)
{
    if (err < 0 || err >= ERR_NUM)
        return 0;
    return error_count[err];
}

void allocator_reset_errors()
{
    for (int i = 0; i < ERR_NUM; i++)
    {
        error_count[i] = 0;
    }
}
