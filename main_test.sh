#!/bin/bash
printf "Main tests:\n"

printf "\n \nFirst-fit with insert to head:\n"

gcc -DMEM_SIZE=1024 -DMEM_DEBUG=0 -DZONES=0 -DMERGE=0 -DFIT_TYPE=0 main.c allocator.c freelist.c -o test
./test
rm -f test

printf "\n \nFirst-fit with merge and insert in address order:\n"

gcc -DMEM_SIZE=1024 -DMEM_DEBUG=0 -DZONES=0 -DMERGE=1 -DFIT_TYPE=0 main.c allocator.c freelist.c -o test
./test
rm -f test

printf "\n \nBest-fit with insert to head:\n"

gcc -DMEM_SIZE=1024 -DMEM_DEBUG=0 -DZONES=0 -DMERGE=0 -DFIT_TYPE=1 main.c allocator.c freelist.c -o test
./test
rm -f test

printf "\n \nBest-fit with merge and insert in address order:\n"

gcc -DMEM_SIZE=1024 -DMEM_DEBUG=0 -DZONES=0 -DMERGE=1 -DFIT_TYPE=1 main.c allocator.c freelist.c -o test
./test
rm -f test
