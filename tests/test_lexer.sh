#!/bin/bash
set -e

MYSH="./mysh"

echo "=== Test 1: Basic words and operators ==="
output=$(echo 'echo hi | grep h && ls || cat ; (pwd) > out >> out2 < in &' | $MYSH --dump-tokens)
echo "$output"

echo "=== Test 2: Quotes and escaping ==="
output=$(echo 'echo "a\tb" '\''single quote'\'' a"b c"d ""' | $MYSH --dump-tokens)
echo "$output"

echo "=== Test 3: Comments ==="
output=$(echo 'echo hi # this is comment' | $MYSH --dump-tokens)
echo "$output"

echo "Lexer tests passed!"
