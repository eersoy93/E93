#!/usr/bin/env python3
# DESCRIPTION: E93 Shell Command Tables Test
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.

"""Checks that the shell (src/shell/command.c, the names and the help of
the commands, for HELP) and the kernel (src/kernel/command_service.c, what
the commands do) have the same commands: each command of the shell that
the shell does not run itself must be in the kernel's table, and the
kernel must not have commands that HELP does not show. Both tables are in
alphabetical order."""

import os
import re
import sys


def main(source):
    with open(os.path.join(source, "shell", "command.c")) as file:
        shell_text = file.read()
    with open(os.path.join(source, "kernel", "command_service.c")) as file:
        kernel_text = file.read()

    shell_entries = re.findall(r'\{\s*\.name = "([A-Z0-9]+)",(.*?)\n    \}', shell_text, re.S)
    shell_names = [name for name, _ in shell_entries]
    own = [name for name, body in shell_entries if ".function" in body]
    kernel_names = re.findall(r'^    \{ "([A-Z0-9]+)", ', kernel_text, re.M)

    errors = []
    if not shell_names or not kernel_names:
        errors.append("no commands found")
    if shell_names != sorted(shell_names):
        errors.append("the shell's commands are not in alphabetical order")
    if kernel_names != sorted(kernel_names):
        errors.append("the kernel's commands are not in alphabetical order")
    # The shell runs END, EXIT, HELP, RUN, SHELL and the commands of the
    # batch files itself (src/shell/batch.c)
    shell_own = ["CALL", "ECHO", "END", "EXIT", "GOTO", "HELP", "IF", "PAUSE", "REM", "RUN", "SET", "SHELL", "SHIFT"]
    if own != shell_own:
        errors.append("the shell runs %s itself, not %s" % (own, ", ".join(shell_own)))
    expected = [name for name in shell_names if name not in own]
    if kernel_names != expected:
        errors.append("the kernel has %s, the shell %s" % (kernel_names, expected))

    for error in errors:
        print("FAIL test_commands.py: %s" % error)
    if not errors:
        print("Command tables: %d commands, %d run by the shell" % (len(shell_names), len(own)))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "../src"))
