#!/bin/bash
set -e

MYSH="./mysh"

echo "=== Test 1: Background jobs and wait without args ==="
start_time=$(date +%s)
$MYSH -c "sleep 0.3 & sleep 0.3 & wait"
end_time=$(date +%s)
diff=$((end_time - start_time))
if [ "$diff" -ge 1 ]; then
    echo "Warning: Background jobs ran sequentially instead of parallel? Took $diff s"
fi

echo "=== Test 2: Wait with job spec %n ==="
$MYSH -c "sleep 0.2 & wait %1"

echo "=== Test 3: Kill background job ==="
set +e
$MYSH -c "sleep 10 & kill %1; wait %1"
code=$?
echo "Killed job exit code: $code"
set -e

echo "Job tests passed!"
