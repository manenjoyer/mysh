#!/usr/bin/env python3
import os
import pty
import time
import sys

import select

def test_pty():
    master, slave = pty.openpty()
    pid = os.fork()
    if pid == 0:
        os.setsid()
        import fcntl
        import termios
        try:
            fcntl.ioctl(slave, termios.TIOCSCTTY, 0)
        except Exception:
            pass
        os.close(master)
        os.dup2(slave, 0)
        os.dup2(slave, 1)
        os.dup2(slave, 2)
        os.close(slave)
        os.execl("./mysh", "mysh")
        sys.exit(1)

    os.close(slave)

    def read_until(pattern, timeout=3.0):
        start = time.time()
        buf = b""
        while time.time() - start < timeout:
            r, _, _ = select.select([master], [], [], 0.1)
            if r:
                try:
                    chunk = os.read(master, 1024)
                    if chunk:
                        buf += chunk
                        if pattern in buf:
                            return buf
                except OSError:
                    break
        return buf

    try:
        # 1. Wait for initial prompt
        res = read_until(b"mysh$ ")
        assert b"mysh$ " in res, f"Prompt not found: {res}"

        # 2. Test simple command and history
        os.write(master, b"echo history_test_cmd\r")
        res = read_until(b"history_test_cmd")
        assert b"history_test_cmd" in res, f"Expected output not found: {res}"

        read_until(b"mysh$ ")

        # 3. Test Up arrow (\\x1b[A) to recall previous command
        os.write(master, b"\x1b[A")
        time.sleep(0.1)
        os.write(master, b"\r")
        res = read_until(b"history_test_cmd")
        assert b"history_test_cmd" in res, f"History recall failed: {res}"

        read_until(b"mysh$ ")

        # 4. Test Tab completion from current directory
        # In current directory, we have 'Makefile'. Type 'Make' then Tab
        os.write(master, b"cat Make\t\r")
        res = read_until(b"Makefile")
        assert b"Makefile" in res, f"Tab completion failed: {res}"

        read_until(b"mysh$ ")

        # 5. Test jobs command
        os.write(master, b"sleep 3 &\r")
        time.sleep(0.1)
        read_until(b"mysh$ ")
        os.write(master, b"jobs\r")
        res = read_until(b"sleep 3")
        assert b"sleep 3" in res, f"Jobs command failed: {res}"

        # Kill background job
        os.write(master, b"kill %1\r")
        time.sleep(0.1)
        read_until(b"mysh$ ")

        # 6. Exit
        os.write(master, b"exit 0\r")
        time.sleep(0.2)

        print("Interactive PTY tests (History, Tab completion, Jobs) PASSED successfully!")
    finally:
        os.close(master)
        os.waitpid(pid, 0)

if __name__ == "__main__":
    test_pty()
