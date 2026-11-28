#!/bin/bash
# Runs every unit test binary of a build, inside a --network none container.
cd "$1" || exit 2
pass=0; fail=0; failed=()
for t in *.test; do
    if QT_QPA_PLATFORM=offscreen timeout 300 ./$t > /tmp/$t.log 2>&1 || [ $? -eq 77 ]; then  # 77 = skipped (CTest convention)
        pass=$((pass+1)); grep -q "^SKIPPED" /tmp/$t.log && echo "$t: $(grep -m1 "^SKIPPED" /tmp/$t.log)"
    else
        fail=$((fail+1)); failed+=("$t")
        echo "=== $t FAILED ==="; tail -25 /tmp/$t.log
    fi
done
echo "unit tests: $pass passed, $fail failed ${failed[*]}"
grep -h "Totals\|all tests passed" /tmp/ikev2*.log /tmp/closetcp*.log
[ $fail -eq 0 ]
