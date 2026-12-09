# Assignment 3: Dynamic Memory Management

### Martin Oliver Li Ma, CID: 02654816
### Rupert Lam, CID : 02675126
---

Every part of the assignment is implemented. I further implement detectors for memory leaks, double frees and use-after-free. Each version can be selected at compile time using compile-time macros, the idea comes from the include guard and I did some research to figure out how to use it:

| Macro |Default| How to use it |
|-|-|-|
| `-DFIT_TYPE=` |1| 0 for first-fit and 1 for best-fit |
| `-DMERGE=`| 1|0 for inserting to head without merging and 1 for inserting in address order with merging |
|`-DZONES=`|1|0 for single heap version and 1 for three size-class zones|
|`-DMEM_SIZE=`|10 MB| set the total memory size in bytes
|`-DMEM_DEBUG=`|1|1 turns on the expensive checks: 1. poison freed memory to catch use-after-free. 2. walk through the whole arena to catch double free after a merge and free a pointer not a header. 0 keeps only the cheap header state checks|

## Test Scripts

We used a lot of scripts for testing in IAC module so I apply the same idea:

| File | Contents |
|------|----------|
| `main_test.sh` | Runs the basic test for the four Version 1 / Version 2 combinations |
| `stress_test.sh` | Runs the stress test for the four single-heap combinations (Part 4, cases 1 to 3) |
| `sweep.sh` | Finds the tipping point with merging on (Part 4, case 4). Results go to `logs/`. This took a while on my M1 pro macbook so the log is kept.|
| `zones_test.sh` | Runs the stress test on the three-zone version (Part 5) |
| `detector_test.sh` | Runs `test_detectors.c` in all 16 flag combinations |

The stress test reads an optional `SEED` environment variable (otherwise it seeds with the time).`LIVE` (number of concurrently live allocations to keep) can be changed with macro `-DLIVE=` (default = 512).

## Results

### Basic test (Part 2 and 3, `main_test.sh`)

At `MEM_SIZE = 1024`, every combination completed all 45 allocations in my runs, with about 200 bytes still free
and only 1 to 4 blocks left in the freelist.

### Stress test, single heap (Part 4, cases 1 to 3, `stress_test.sh`)

| | First-fit, no merge | Best-fit, no merge | First-fit, merge | Best-fit, merge |
|---|---|---|---|---|
| Successful requests | 21.21% | 78.22% | 100.00% | 100.00% |
| Requests to first failure | 837 | 1755 | no failure | no failure |
| Freelist length (final / max) | 7453 / 7453 | 2365 / 2367 | 104 / 108 | 70 / 92 |
| External fragmentation (final / max) | 0.9996 / 0.9996 | 0.9957 / 0.9959 | 0.2587 / 0.5588 | 0.2856 / 0.4731 |

Observations:
- Without merging the heap breaks into thousands of small blocks, and external fragmentation reaches almost 1, like Figure 6.
- Best-fit lasts about three times longer than first-fit before the first failure.
  First-fit keeps cutting the first large blocks it meets, while best-fit preserves them for large requests.
- Merging changes everything: the freelist stays around 100 blocks, fragmentation stays near 0.25 to 0.5,
  and no request fails at the default pressure (`LIVE = 512`).

### Tipping point with merging (Part 4, case 4, `sweep.sh`)

I did a rough run across 510 to 710 with a gap of 20 for the first time, then a precised run between 560 to 610.

`sweep.sh` runs 100 seeds for each value.
The logs in `logs/` give the number of failing seeds out of 100.

| | First failures appear | About half the seeds fail | Every seed fails |
|---|---|---|---|
| First-fit + merge | LIVE = 565 | LIVE = 588 | LIVE $\ge$ 600 |
| Best-fit + merge | LIVE = 569 | LIVE = 591 | LIVE $\ge$ 604 |

At around 600 live blocks with an average size of 16 KB, the live data alone is close to 10 MB,
so failures there come from the heap really being full. Best-fit holds on slightly longer.

### Three zones (Part 5, `zones_test.sh`)

| | First-fit, merge | Best-fit, merge |
|---|---|---|
| Successful requests | 74.86% | 75.06% |
| Requests to first failure | 416 | 442 |
| Freelist length (final / max) | 110 / 119 | 119 / 137 |
| Overall fragmentation (final / max) | 0.3876 / 0.5755 | 0.3806 / 0.5767 |
| TINY fragmentation (final) | 0.0001 | 0.0003 |
| SMALL fragmentation (final) | 0.0462 | 0.0885 |
| MEDIUM fragmentation (final) | 0.9020 | 0.9696 |

TINY and SMALL stay almost unfragmented. But with this workload, the three-zone version fails much earlier than the single heap with merging (76% against 100%). Requests are uniform from 1 byte to 32 KB, so about 75% of them (and most of the bytes) are MEDIUM, yet MEDIUM only gets 6 MB. Escalation only goes to larger zones, so MEDIUM requests cannot use the roughly 3.5 MB left free in TINY and SMALL. The zone sizes suit workloads dominated by small objects.

## Extension: misuse detection

`allocator.c` detects four kinds of misuse. Each one is reported with `printf` and counted
(`allocator_error_count(err)`, `allocator_reset_errors()`):

```c++
//kinds of misuse the allocator detects
enum MemError{
    ERR_DOUBLE_FREE,
    ERR_INVALID_FREE,    //free an unallocated block
    ERR_USE_AFTER_FREE,
    ERR_NUM
};
```

| Misuse | How it is detected | `MEM_DEBUG=0` | `MEM_DEBUG=1` |
|-|-|-|-|
| Double free | `sfree` finds the header already marked `BLOCK_FREE` and refuses to free it again | yes | yes |
| Double free after the block merged into a neighbour | `sfree` walks the arena and finds the pointer inside a free block | mostly (the absorbed header keeps its free state, but it may be overwritten by a later allocation and free) | yes |
| Invalid free | The pointer is outside every arena, or does not point at the start of an allocated block | almost yes (only when the "block" that the pointer points to coincidentally have the "state" value `BLOCK_ALLOC`) | yes|
| Use-after-free | Freed payloads are filled with `FREE_POISON`. A changed byte is reported when the block is handed out again or when `allocator_check_uaf()` scans the free blocks | no |almost yes(the edge case is only writing `FREE_POISON` to freed memory) |
| Memory leaks | `allocator_check_leaks(&bytes)` walks every arena and lists the blocks that are still allocated, with size and address | yes | yes |

Reads of freed memory cannot be detected this way unless all reads go through the allocator which is unrealistic, only writes are detected.

### Testbench

`test_detectors.c` checks each detector with cases that must be flagged (leaks, double frees, double free after merging, stack and interior pointers, writes after free found by the scan and on reallocation) and cases that must not be flagged (`sfree(NULL)`, reusing a freed block, writing to live neighbours of a freed block, a block that spans across merged headers, and a random 20,000 legal request workload). `detector_test.sh` runs it in all 16 combinations of
`MEM_DEBUG`, `ZONES`, `MERGE` and `FIT_TYPE` flags. All of them pass.

### Cost

The detectors do not change any allocation decision: the stress test output is identical with and without them.

The cheap checks are effectively free. Almost all of the cost of full mode comes from writing and checking the poison,
so `MEM_DEBUG=0` is used for the performance measurements and `MEM_DEBUG=1` for debugging.

### Individual Contribution

Both of us completed the assignment independently and we compared our code at the end to choose the one with better performance.

Martin implemented the detectors and the compile-time macros as extensions.