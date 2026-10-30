#!/bin/bash
set -e

echo "========================================"
echo " Running Lexer & Parser Test Suite"
echo "========================================"

cd "$(dirname "$0")/.."

echo "[1/3] Running Lexer tests..."
./tests/test_lexer.sh

echo "[2/3] Running Parser AST tests..."
./tests/test_parser.sh

echo "[3/3] Running Syntax Error tests..."
./tests/test_syntax_errors.sh

echo "========================================"
echo " ALL TESTS PASSED SUCCESSFULLY! (3/3)"
echo "========================================"
