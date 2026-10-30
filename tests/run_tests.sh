#!/bin/bash
set -e

echo "========================================"
echo " Running mysh Comprehensive Test Suite"
echo "========================================"

cd "$(dirname "$0")/.."

echo "[1/6] Running Lexer tests..."
./tests/test_lexer.sh

echo "[2/6] Running Parser AST tests..."
./tests/test_parser.sh

echo "[3/6] Running Syntax Error tests..."
./tests/test_syntax_errors.sh

echo "[4/6] Running Command Execution tests..."
./tests/test_exec.sh

echo "[5/6] Running Job Control tests..."
./tests/test_jobs.sh

echo "[6/6] Running Interactive PTY (History, Tab completion, Jobs) tests..."
python3 tests/test_interactive.py

echo "========================================"
echo " ALL TESTS PASSED SUCCESSFULLY! (6/6)"
echo "========================================"
