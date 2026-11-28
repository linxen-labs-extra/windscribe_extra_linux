#!/bin/bash
# Runs every unit test binary of a build, inside a --network none container.
cd "$1" || exit 2
pass=0; fail=0; failed=()
for t in *.test; do
    if QT_QPA_PLATFORM=offscreen timeout 300 ./$t > /tmp/$t.log 2>&1; then
        pass=$((pass+1))
    else
        fail=$((fail+1)); failed+=("$t")
        echo "=== $t FAILED ==="; tail -25 /tmp/$t.log
    fi
done
echo "unit tests: $pass passed, $fail failed ${failed[*]}"
grep -h "Totals\|all tests passed" /tmp/ikev2*.log
[ $fail -eq 0 ]
