#!/bin/bash
set -e

MYSH="./mysh"

echo "=== Test Parser AST ==="
output=$(echo 'echo hello > out.txt | cat; (cd .. && pwd) > out2.txt & echo done' | $MYSH --dump-ast)
echo "$output"

echo "Parser AST test passed!"
