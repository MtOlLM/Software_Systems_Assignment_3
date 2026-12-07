pass=0
fail=0

for debug in 1 0; do
for zones in 1 0; do
for merge in 1 0; do
for fit in 1 0; do
    flags="-DMEM_DEBUG=$debug -DZONES=$zones -DMERGE=$merge -DFIT_TYPE=$fit"
    if ! gcc -Wall $flags test_detectors.c allocator.c freelist.c -o test_detectors; then
        echo "BUILD FAILED: $flags"
        fail=$((fail + 1))
        continue
    fi

    #detector reports are mixed into the output, it is only shown for failing runs
    if ./test_detectors > test_out.txt; then
        echo "PASS  $flags  ($(tail -1 test_out.txt))"
        pass=$((pass + 1))
    else
        echo "FAIL  $flags"
        cat test_out.txt test_err.txt
        fail=$((fail + 1))
    fi
done
done
done
done

rm -f test_detectors test_out.txt
echo "$pass configurations passed, $fail failed"
[ $fail -eq 0 ]
