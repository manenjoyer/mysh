#!/bin/bash
set -e

MYSH="./mysh"

echo "=== Test 1: Echo and Builtins ==="
out=$($MYSH -c "echo hello world")
[ "$out" = "hello world" ] || { echo "Mismatch: $out"; exit 1; }

out=$($MYSH -c "echo -n no-newline; echo yes")
[ "$out" = "no-newlineyes" ] || { echo "Mismatch: $out"; exit 1; }

echo "=== Test 2: Redirections <, >, >> ==="
rm -f /tmp/mysh_test_redir.txt
$MYSH -c "echo line1 > /tmp/mysh_test_redir.txt"
$MYSH -c "echo line2 >> /tmp/mysh_test_redir.txt"
out=$($MYSH -c "cat < /tmp/mysh_test_redir.txt")
expected=$(printf "line1\nline2")
[ "$out" = "$expected" ] || { echo "Mismatch: $out vs $expected"; exit 1; }

# Redirection with builtin
$MYSH -c "pwd > /tmp/mysh_test_pwd.txt"
out=$(cat /tmp/mysh_test_pwd.txt)
expected=$(pwd)
[ "$out" = "$expected" ] || { echo "Mismatch: $out vs $expected"; exit 1; }

echo "=== Test 3: Pipelines ==="
out=$($MYSH -c "printf 'a\nb\nc\n' | grep b | tr b B")
[ "$out" = "B" ] || { echo "Pipeline mismatch: $out"; exit 1; }

out=$($MYSH -c "printf 'apple\nbanana\ncherry\n' | grep an | wc -l")
[ "$out" -eq 1 ] || { echo "Pipeline wc mismatch: $out"; exit 1; }

echo "=== Test 4: Subshells ==="
cur_dir=$(pwd)
out=$($MYSH -c "(cd /tmp && pwd); pwd")
expected=$(printf "/tmp\n$cur_dir")
[ "$out" = "$expected" ] || { echo "Subshell mismatch: $out vs $expected"; exit 1; }

echo "=== Test 5: AND-OR lists ==="
out=$($MYSH -c "true && echo first || echo second")
[ "$out" = "first" ] || { echo "AND-OR mismatch: $out"; exit 1; }

out=$($MYSH -c "false && echo first || echo second")
[ "$out" = "second" ] || { echo "AND-OR mismatch: $out"; exit 1; }

echo "=== Test 6: Exit codes (127, 126) ==="
set +e
$MYSH -c "nonexistent_command_12345" 2> /dev/null
code=$?
[ "$code" -eq 127 ] || { echo "Expected 127, got $code"; exit 1; }

touch /tmp/mysh_nonexec.sh
chmod -x /tmp/mysh_nonexec.sh
$MYSH -c "/tmp/mysh_nonexec.sh" 2> /dev/null
code=$?
[ "$code" -eq 126 ] || { echo "Expected 126, got $code"; exit 1; }
set -e

echo "=== Test 7: Exec builtin ==="
out=$($MYSH -c "exec echo from_exec")
[ "$out" = "from_exec" ] || { echo "Exec mismatch: $out"; exit 1; }

echo "All execution tests passed!"
