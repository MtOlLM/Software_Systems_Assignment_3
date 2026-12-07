/*
READ ME
This is a test for the misuse detection in smalloc and sfree
- Memory leaks: blocks that are never freed must be listed by allocator_check_leaks
- Double frees: freeing a block twice must be rejected, also after it merged with a neighbour
- Invalid frees: pointers smalloc never returned must be rejected
- Use after free: writes into freed memory must be found (only with MEM_DEBUG=1)

Every case prints what was detected and what was expected.

Cases expecting 0 are the ones that must NOT be flagged.
- Ends with a random workload (like the stress test) that uses memory correctly, so nothing should be flagged.
- Returns 1 if any case fails. Run every configuration with ./run_tests.sh
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "allocator.h" // smalloc, sfree, allocator_check_leaks, allocator_check_uaf, allocator_error_count
#include "freelist.h"  // MEM_DEBUG

// Random workload parameters
#define N_REQUESTS 20000       // total number of allocation requests
#define MAX_REQ_SIZE 16 * 1024 // cap on a single request size (bytes)
#define LIVE 200               // number of concurrently live allocations
#define D_FREQ 64              // every D_FREQ requests, free a random live block

static int checks = 0;
static int failures = 0;

static inline size_t rand_size() { return (size_t)(rand() % MAX_REQ_SIZE) + 1; }

static void set_mem(void *p, int val, size_t size)
{
    for (size_t i = 0; i < size; i++)
    {
        *((char *)p + i) = val;
    }
}

// Errors of every kind detected since the last allocator_reset_errors()
static size_t total_errors()
{
    return allocator_error_count(ERR_DOUBLE_FREE) + allocator_error_count(ERR_INVALID_FREE) +
           allocator_error_count(ERR_USE_AFTER_FREE);
}

// Print one case and count it as failed if the result is not what was expected
static void expect(const char *what, size_t got, size_t want)
{
    checks++;
    if (got != want)
        failures++;
    printf("\t%s %zu (expected %zu) %s\n", what, got, want, got == want ? "ok" : "FAILED");
}

int main(void)
{
    srand(67); // fixed seed so every run is the same

    void *a, *b, *c, *p, *q, *keep, *guard;
    size_t bytes, free_before;

    printf("\nMERGE=%d FIT_TYPE=%d ZONES=%d MEM_DEBUG=%d\n", MERGE, FIT_TYPE, ZONES, MEM_DEBUG);

    // Memory leaks
    printf("\nMemory Leaks: \n");

    a = smalloc(100);   // TINY
    b = smalloc(2000);  // SMALL
    c = smalloc(20000); // MEDIUM
    sfree(b);

    expect("Leaked blocks after freeing 1 of 3", allocator_check_leaks(&bytes), 2);
    // a block can be a little bigger than the request
    expect("Leaked bytes cover both requests", bytes >= 100 + 20000, 1);

    sfree(a);
    sfree(c);
    expect("Leaked blocks after freeing all of them", allocator_check_leaks(&bytes), 0);
    expect("Leaked bytes after freeing all of them", bytes, 0);

    // Double frees
    printf("\nDouble Frees: \n");
    allocator_reset_errors();

    keep = smalloc(64); // live neighbours so p does not merge with anything
    p = smalloc(64);
    guard = smalloc(64);
    sfree(p);
    free_before = allocator_free_mem_size();
    sfree(p);
    expect("Same block freed twice", allocator_error_count(ERR_DOUBLE_FREE), 1);
    expect("Free memory changed by the second free", allocator_free_mem_size() != free_before, 0);

    // a and b are neighbours, b is merged into a when it is freed
    a = smalloc(128);
    b = smalloc(128);
    sfree(a);
    sfree(b);
    allocator_reset_errors();
    sfree(b);
    expect("Block freed again after being merged", allocator_error_count(ERR_DOUBLE_FREE), 1);

    sfree(keep);
    sfree(guard);

    // these must not be flagged: freeing a block that was handed out again, and sfree(NULL)
    allocator_reset_errors();
    p = smalloc(200);
    sfree(p);
    q = smalloc(200);
    expect("Freed block handed out again at the same address", q == p, 1);
    sfree(q);
    sfree(NULL);
    sfree(NULL);
    expect("Errors from reuse and sfree(NULL)", total_errors(), 0);

    // invalid frees
    printf("\nInvalid Frees: \n");
    allocator_reset_errors();

    int stack = 0;
    p = smalloc(256);
    // with MEM_DEBUG=0 sfree only reads the state in front of the pointer
    set_mem(p, 0, 256);
    sfree(&stack);         // not in any arena
    sfree((char *)p + 16); // inside a live block
    expect("Stack pointer and pointer into a live block", allocator_error_count(ERR_INVALID_FREE), 2);

    allocator_reset_errors();
    sfree(p);
    expect("Errors from freeing the real pointer", total_errors(), 0);

    // Use after free
    printf("\nUse After Free: \n");

    if (MEM_DEBUG)
    {
        allocator_reset_errors();

        keep = smalloc(64);
        p = smalloc(64);
        guard = smalloc(64);
        sfree(p);
        ((char *)p)[10] = 'x'; // write after free
        expect("Write into a freed block, found by the scan", allocator_check_uaf(), 1);
        expect("Same write reported a second time", allocator_check_uaf(), 0);
        sfree(keep);
        sfree(guard);

        p = smalloc(300);
        sfree(p);
        ((char *)p)[299] = 'x'; // last byte of the freed block
        allocator_reset_errors();
        q = smalloc(300); // smalloc checks the block before handing it out
        expect("Write into a freed block, found when reused",
               allocator_error_count(ERR_USE_AFTER_FREE) + allocator_check_uaf(), 1);
        sfree(q);

        // these must not be flagged: writes to live blocks next to a freed one,
        // and a new block covering headers that were merged away
        allocator_reset_errors();
        a = smalloc(1000);
        b = smalloc(1000);
        c = smalloc(1000);
        set_mem(a, 'a', 1000);
        set_mem(b, 'b', 1000);
        set_mem(c, 'c', 1000);
        sfree(b);
        set_mem(a, 'A', 1000);
        set_mem(c, 'C', 1000);
        sfree(a);
        sfree(c);

        void *small[8];
        for (int i = 0; i < 8; i++)
            small[i] = smalloc(100);
        for (int i = 0; i < 8; i++)
            sfree(small[i]);
        p = smalloc(8 * (100 + sizeof(common_header_t)));
        set_mem(p, 'p', 8 * (100 + sizeof(common_header_t)));
        sfree(p);

        expect("Errors from legal writes", total_errors() + allocator_check_uaf(), 0);
    }
    else
    {
        printf("\tskipped (MEM_DEBUG is 0)\n");
    }

    // Random workload that uses memory correctly
    printf("\nRandom Workload: \n");
    allocator_reset_errors();

    void *pool[LIVE];
    for (size_t k = 0; k < LIVE; ++k)
        pool[k] = NULL;
    size_t idx = 0;

    for (size_t i = 0; i < N_REQUESTS; ++i)
    {
        size_t sz = rand_size();
        p = smalloc(sz);

        if (p)
        {
            set_mem(p, (int)(i & 0xFF), sz); // use every byte of the block
            if (pool[idx])
                sfree(pool[idx]); // drop the old one in this slot
            pool[idx] = p;
            idx = (idx + 1) % LIVE;
        }

        // Every D_FREQ requests, free a random live slot to create holes
        if ((i + 1) % D_FREQ == 0)
        {
            size_t k = (size_t)(rand() % LIVE);
            if (pool[k])
            {
                sfree(pool[k]);
                pool[k] = NULL;
            }
        }
    }

    expect("Use after free in freed blocks", allocator_check_uaf(), 0);
    for (size_t k = 0; k < LIVE; ++k)
        sfree(pool[k]);
    expect("Errors during the workload", total_errors(), 0);
    expect("Leaked blocks after freeing everything", allocator_check_leaks(NULL), 0);

    // Final report
    printf("\n%d checks, %d failed\n", checks, failures);

    return failures ? 1 : 0;
}
