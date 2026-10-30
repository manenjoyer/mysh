#!/bin/bash

MYSH="./mysh"

echo "=== Test Syntax Errors ==="

# Test unclosed quote
$MYSH -c "echo 'unclosed" 2> /dev/null
code=$?
if [ $code -ne 2 ]; then
    echo "FAILED: unclosed quote exit code $code != 2"
    exit 1
fi
echo "Unclosed quote exit code: $code (OK)"

# Test trailing pipe
$MYSH -c "echo foo |" 2> /dev/null
code=$?
if [ $code -ne 2 ]; then
    echo "FAILED: trailing pipe exit code $code != 2"
    exit 1
fi
echo "Trailing pipe exit code: $code (OK)"

# Test empty command with redir only
$MYSH -c "> out" 2> /dev/null
code=$?
if [ $code -ne 2 ]; then
    echo "FAILED: redirection without word exit code $code != 2"
    exit 1
fi
echo "Redirection without word exit code: $code (OK)"

echo "Syntax error tests passed!"
