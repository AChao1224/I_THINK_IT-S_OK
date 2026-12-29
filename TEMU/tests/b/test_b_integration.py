#!/usr/bin/env python3
"""Integration tests for B's expression and watchpoint modules.

This test builds the *real* TEMU production sources (no expression or
watchpoint test doubles), using only the portable readline stub, then drives
the command layer with p/x/w/info w/d/si/c.  It covers:

- expression evaluation through p and x;
- invalid expressions and division by zero (no assertion/abort);
- watchpoint add/display/delete/recycle and error messages;
- simultaneous watchpoint triggers and a single stop;
- one-shot triggers (a following c does not stop on the same change);
- the 32-slot watchpoint pool limit.

Run from TEMU/:
    python3 tests/b/test_b_integration.py
    make test-b
"""

from __future__ import annotations

import os
import shutil
import sys
from pathlib import Path

# Importing C's test helper must not leave __pycache__ in tests/c/.
sys.dont_write_bytecode = True

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]  # .../TEMU
WORK = HERE / ".work"

# Reuse C's compiler discovery/runner helpers (C owns the test framework).
C_DIR = ROOT / "tests" / "c"
sys.path.insert(0, str(C_DIR))
import test_c_integration as ctest  # noqa: E402


FIXTURE_INSTRUCTIONS = [
    0x142468AC,  # lu12i.w $t0, 0x12345
    0x0399E18C,  # ori $t0, $t0, 0x678
    0x03AAF00D,  # ori $t1, $zero, 0xabc
    0x0015358E,  # or $t2, $t0, $t1
    0x80000000,  # TEMU trap
]


def write_fixtures(directory: Path) -> None:
    ctest.make_fixtures(directory)
    # ctest.make_fixtures uses the same instruction sequence; keep this
    # constant in sync so the expected words below are obvious.
    (directory / "inst.bin").write_bytes(
        b"".join(instruction.to_bytes(4, "little") for instruction in FIXTURE_INSTRUCTIONS)
    )


def run_case(name: str, commands: str):
    case_dir = WORK / name
    write_fixtures(case_dir)
    result = ctest.run(
        [str(binary), "test"],
        cwd=case_dir,
        input_bytes=commands.encode("ascii"),
    )
    stdout = result.stdout.decode("utf-8", "replace")
    stderr = result.stderr.decode("utf-8", "replace")
    ctest.check(result.returncode == 0, f"{name} exited non-zero", stdout, stderr)
    (case_dir / "commands.txt").write_text(commands, encoding="ascii")
    (case_dir / "stdout.txt").write_text(stdout, encoding="utf-8")
    return stdout


def main() -> int:
    global binary

    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)

    compiler, compiler_flags = ctest.find_toolchain()
    print("compiler:", " ".join(compiler))

    include_flags = [
        "-I", str(ROOT / "temu" / "include"),
        "-I", str(ROOT / "temu" / "include" / "cpu"),
        "-I", str(ROOT / "temu" / "include" / "memory"),
        "-I", str(ROOT / "temu" / "include" / "monitor"),
        "-I", str(C_DIR / "readline_stub"),
    ]

    # 0. B's C-level unit test (expressions + watchpoint pool).
    unit_binary = WORK / ("test_expr_watchpoint.exe" if os.name == "nt" else "test_expr_watchpoint")
    ctest.compile_binary(
        compiler,
        compiler_flags + include_flags,
        [
            str(HERE / "test_expr_watchpoint.c"),
            str(ROOT / "temu" / "src" / "monitor" / "expr.c"),
            str(ROOT / "temu" / "src" / "monitor" / "watchpoint.c"),
            str(ROOT / "temu" / "src" / "cpu" / "reg.c"),
        ],
        unit_binary,
    )
    unit_result = ctest.run([str(unit_binary)], cwd=WORK)
    unit_stdout = unit_result.stdout.decode("utf-8", "replace")
    unit_stderr = unit_result.stderr.decode("utf-8", "replace")
    ctest.check(
        unit_result.returncode == 0,
        "B unit test exited non-zero",
        unit_stdout,
        unit_stderr,
    )
    ctest.check(
        "B unit test: PASS" in unit_stdout,
        "B unit test did not report PASS",
        unit_stdout,
        unit_stderr,
    )
    print("B unit test: PASS")

    sources = [ROOT / "temu" / "src" / "main.c"]
    for subdir in ("cpu", "memory", "monitor"):
        sources.extend(sorted((ROOT / "temu" / "src" / subdir).glob("*.c")))
    sources.append(C_DIR / "readline_stub" / "readline_stub.c")

    binary = WORK / ("temu_b.exe" if os.name == "nt" else "temu_b")
    ctest.compile_binary(
        compiler,
        compiler_flags + include_flags,
        [str(path) for path in sources],
        binary,
    )

    # 1. Expression command surface + watchpoint add/display/delete.
    commands_a = """\
p 1 + 2 * 3
p 0xffffffff + 1
p -1
p $pc
p $t0
p $ra
p $t0 == 0x12345678
p 1 || 0 && 0
p (1 + 2
p 1 / 0
p bad
x 1 0x80000000
x 1 0x80000000 + 4
x 1 bad
w bad
w $t0
w $t0 + 1
info w
d 0
info w
d 0
d 99
d abc
d 1
info w
q
"""
    stdout_a = run_case("expressions", commands_a)

    expected_a = [
        "Expression 1 + 2 * 3:\t0x00000007\t7",
        "Expression 0xffffffff + 1:\t0x00000000\t0",
        "Expression -1:\t0xffffffff\t4294967295",
        "Expression $pc:\t0x80000000\t2147483648",
        "Expression $t0:\t0x00000000\t0",
        "Expression $ra:\t0x00000000\t0",
        "Expression $t0 == 0x12345678:\t0x00000000\t0",
        "Expression 1 || 0 && 0:\t0x00000001\t1",
        "Invalid expression: (1 + 2",
        "Invalid expression: 1 / 0",
        "Invalid expression: bad",
        "0x80000000:\t0x142468ac",
        "0x80000004:\t0x0399e18c",
        "Watchpoint 0: $t0",
        "Watchpoint 1: $t0 + 1",
        "Watchpoint 0 deleted.",
        "No watchpoint 0.",
        "No watchpoint 99.",
        "Usage: d N  (N is a watchpoint number)",
        "No watchpoints.",
    ]
    for fragment in expected_a:
        ctest.check(fragment in stdout_a, f"missing output: {fragment!r}", stdout_a, "")
    ctest.check(
        stdout_a.count("Invalid expression: bad") == 3,
        "p/x/w did not all reject 'bad'",
        stdout_a,
        "",
    )

    # 2. One watchpoint, one trigger, and c must not retrigger immediately.
    commands_b = """\
w $t0 == 0x12345678
si 10
info r
c
info r
q
"""
    stdout_b = run_case("trigger_once", commands_b)
    ctest.check(
        "Watchpoint 0 triggered: $t0 == 0x12345678 (0x00000000 -> 0x00000001)"
        in stdout_b,
        "expected a single watchpoint trigger message",
        stdout_b,
        "",
    )
    ctest.check(
        "$pc\t\t0x80000008" in stdout_b,
        "si did not stop early at the watched instruction",
        stdout_b,
        "",
    )
    ctest.check(
        "HIT GOOD TRAP" in stdout_b,
        "c did not continue to the trap after the trigger",
        stdout_b,
        "",
    )
    ctest.check(
        stdout_b.count("Watchpoint 0 triggered") == 1,
        "watchpoint re-triggered without a new value change",
        stdout_b,
        "",
    )

    # 3. Two watchpoints change in the same instruction: print both, stop once.
    commands_c = """\
w $t0
w $t0 + 1
si 10
info r
q
"""
    stdout_c = run_case("trigger_all", commands_c)
    ctest.check(
        "Watchpoint 0 triggered: $t0 (0x00000000 -> 0x12345000)" in stdout_c,
        "first simultaneous trigger missing",
        stdout_c,
        "",
    )
    ctest.check(
        "Watchpoint 1 triggered: $t0 + 1 (0x00000001 -> 0x12345001)" in stdout_c,
        "second simultaneous trigger missing",
        stdout_c,
        "",
    )
    ctest.check(
        "$pc\t\t0x80000004" in stdout_c,
        "si did not stop after the first instruction",
        stdout_c,
        "",
    )

    # 4. Pool exhaustion is reported by the command layer.
    commands_d = "w $t0\n" * 33 + "q\n"
    stdout_d = run_case("pool_full", commands_d)
    ctest.check(
        stdout_d.count("No free watchpoint slot.") == 1,
        "33rd watchpoint did not report a full pool",
        stdout_d,
        "",
    )

    print("B integration test: PASS")
    print("Artifacts: tests/b/.work/")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
