#!/bin/bash
printf "three-zone (TINY/SMALL/MEDIUM) version with merge:\n"

printf "Best-fit:\n"

gcc -DMEM_DEBUG=0 -DZONES=1 -DMERGE=1 -DFIT_TYPE=1 c_allocation_stress_test.c allocator.c freelist.c -o test
./test
rm -f test

printf "\n \nFirst-fit:\n"

gcc -DMEM_DEBUG=0 -DZONES=1 -DMERGE=1 -DFIT_TYPE=0 c_allocation_stress_test.c allocator.c freelist.c -o test
./test
rm -f test
