#!/usr/bin/env python3
"""Regression tests for C's TEMU monitor/trace work.

The production TEMU build needs teammate B's expression and watchpoint
implementations.  This test deliberately replaces exactly those two modules
with small test doubles, so C's command layer and Golden Trace can be
verified independently and repeatably without libreadline or a LoongArch
cross-toolchain.
"""

from __future__ import annotations

import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]  # .../TEMU
WORK = HERE / ".work"


def run(cmd, *, cwd=None, input_bytes=None):
    return subprocess.run(
        cmd,
        cwd=str(cwd) if cwd else None,
        input=input_bytes,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )


def probe_compiler(command):
    """Return the working compiler invocation, or None."""
    probe_dir = WORK / "_probe"
    probe_dir.mkdir(parents=True, exist_ok=True)
    source = probe_dir / "probe.c"
    target = probe_dir / ("probe.exe" if os.name == "nt" else "probe")
    source.write_text("#include <stdio.h>\nint main(void) { return 0; }\n", encoding="ascii")

    base_command = command if isinstance(command, list) else [command]
    executable = base_command[0]
    prefix = Path(executable).resolve().parent.parent if Path(executable).exists() else None

    candidate_flags = [[]]
    if os.name == "nt" and prefix is not None:
        include_dirs = []
        patterns = (
            "x86_64-w64-mingw32/*/include",
            "x86_64-w64-mingw32/include",
            "include",
        )
        for pattern in patterns:
            for path in prefix.glob(pattern):
                if (path / "stdio.h").is_file() and path not in include_dirs:
                    include_dirs.append(path)

        for include_dir in include_dirs:
            lib_candidates = [
                include_dir.parent.parent / "lib",
                include_dir.parent / "lib",
                prefix / "lib",
                prefix / "x86_64-w64-mingw32" / "lib",
            ]
            for lib_dir in lib_candidates:
                if lib_dir.is_dir():
                    candidate_flags.append(
                        ["-isystem", str(include_dir), "-L", str(lib_dir)]
                    )
                    break

    env_cflags = os.environ.get("CFLAGS", "").split()
    for flags in candidate_flags:
        cmd = base_command + env_cflags + flags + [str(source), "-o", str(target)]
        result = run(cmd)
        if result.returncode == 0:
            return base_command, env_cflags + flags
    return None


def find_toolchain():
    candidates = []
    env_cc = os.environ.get("CC")
    if env_cc:
        candidates.append(env_cc)

    for name in ("gcc", "cc", "clang"):
        found = shutil.which(name)
        if found:
            candidates.append(found)

    if os.name == "nt":
        windows_candidates = [
            r"C:\msys-2023\mingw\bin\gcc.exe",
            r"C:\msys64\mingw64\bin\gcc.exe",
            r"C:\msys64\usr\bin\gcc.exe",
            r"C:\TDM-GCC-64\bin\gcc.exe",
            r"C:\mingw64\bin\gcc.exe",
        ]
        for path in windows_candidates:
            if Path(path).is_file():
                candidates.append(path)

    seen = set()
    for candidate in candidates:
        if candidate in seen:
            continue
        seen.add(candidate)
        toolchain = probe_compiler(candidate)
        if toolchain is not None:
            return toolchain
    raise RuntimeError(
        "No working C compiler was found. Set CC to a compiler that can "
        "compile a program including <stdio.h>."
    )


def compile_binary(compiler, flags, sources, output):
    command = compiler + ["-std=gnu99", "-Wall", "-Werror"] + flags + sources + ["-o", str(output)]
    result = run(command)
    if result.returncode != 0:
        sys.stderr.write("Compilation failed:\n")
        sys.stderr.write(" ".join(command) + "\n")
        sys.stderr.write(result.stdout.decode("utf-8", "replace"))
        sys.stderr.write(result.stderr.decode("utf-8", "replace"))
        raise SystemExit(1)


def make_fixtures(directory):
    directory.mkdir(parents=True, exist_ok=True)
    # lu12i.w $t0,0x12345 ; ori $t0,$t0,0x678
    # ori $t1,$zero,0xabc ; or $t2,$t0,$t1 ; custom TEMU trap
    instructions = [
        0x142468AC,
        0x0399E18C,
        0x03AAF00D,
        0x0015358E,
        0x80000000,
    ]
    (directory / "inst.bin").write_bytes(
        b"".join(struct.pack("<I", instruction) for instruction in instructions)
    )
    (directory / "data.bin").write_bytes(struct.pack("<I", 0xDEADBEEF))


def check(condition, message, stdout="", stderr=""):
    if condition:
        return
    sys.stderr.write(f"FAIL: {message}\n")
    if stdout:
        sys.stderr.write("--- stdout ---\n" + stdout + "\n")
    if stderr:
        sys.stderr.write("--- stderr ---\n" + stderr + "\n")
    raise SystemExit(1)


def main():
    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)

    compiler, compiler_flags = find_toolchain()
    print("compiler:", " ".join(compiler))
    print("compiler flags:", " ".join(compiler_flags) or "(defaults)")

    include_flags = [
        "-I", str(ROOT / "temu" / "include"),
        "-I", str(ROOT / "temu" / "include" / "cpu"),
        "-I", str(ROOT / "temu" / "include" / "memory"),
        "-I", str(ROOT / "temu" / "include" / "monitor"),
        "-I", str(HERE / "readline_stub"),
        "-I", str(HERE / "mocks"),
    ]

    # 1. Golden Trace unit test (encoding/filtering/format).
    golden_dir = WORK / "golden"
    golden_dir.mkdir()
    golden_test = WORK / ("test_golden_trace.exe" if os.name == "nt" else "test_golden_trace")
    compile_binary(
        compiler,
        compiler_flags + include_flags,
        [
            str(HERE / "test_golden_trace.c"),
            str(ROOT / "temu" / "src" / "monitor" / "golden_trace.c"),
        ],
        golden_test,
    )
    result = run([str(golden_test)], cwd=golden_dir)
    check(
        result.returncode == 0,
        "Golden Trace unit test failed",
        result.stdout.decode("utf-8", "replace"),
        result.stderr.decode("utf-8", "replace"),
    )
    print(result.stdout.decode("utf-8", "replace").strip())

    # 2. Command-layer + real CPU + trace integration, with B's two modules mocked.
    integration = WORK / ("c_integration.exe" if os.name == "nt" else "c_integration")
    real_sources = [
        ROOT / "temu" / "src" / "main.c",
        ROOT / "temu" / "src" / "cpu" / "exec.c",
        ROOT / "temu" / "src" / "cpu" / "3r-type.c",
        ROOT / "temu" / "src" / "cpu" / "i12-type.c",
        ROOT / "temu" / "src" / "cpu" / "i20-type.c",
        ROOT / "temu" / "src" / "cpu" / "special.c",
        ROOT / "temu" / "src" / "cpu" / "reg.c",
        ROOT / "temu" / "src" / "memory" / "dram.c",
        ROOT / "temu" / "src" / "memory" / "memory.c",
        ROOT / "temu" / "src" / "monitor" / "monitor.c",
        ROOT / "temu" / "src" / "monitor" / "cpu-exec.c",
        ROOT / "temu" / "src" / "monitor" / "ui.c",
        ROOT / "temu" / "src" / "monitor" / "golden_trace.c",
        HERE / "mocks" / "expr_mock.c",
        HERE / "mocks" / "watchpoint_mock.c",
        HERE / "readline_stub" / "readline_stub.c",
    ]
    compile_binary(
        compiler,
        compiler_flags + include_flags,
        [str(path) for path in real_sources],
        integration,
    )

    run_dir = WORK / "run"
    make_fixtures(run_dir)

    commands = """\
x 1 $t0 + 4
si
si 1
info r
x 2 0x80000000
x 1 0x80010000
p 1 + 2 * 3
p $t0 + 4
p bad
x 1 bad
w bad
w $t0 == 0x12345678
info w
d 0
info w
d 99
d abc
info
si 0
si abc
si 1
x 1 0xdeadbeef
info x
help x
not-a-command
si 2
c
c
q
"""
    result = run(
        [str(integration), "test"],
        cwd=run_dir,
        input_bytes=commands.encode("ascii"),
    )
    stdout = result.stdout.decode("utf-8", "replace")
    stderr = result.stderr.decode("utf-8", "replace")
    check(result.returncode == 0, "integration program exited non-zero", stdout, stderr)

    expected_fragments = [
        "0x00000004:\t0x0399e18c",
        "$t0\t\t0x12345678",
        "0x80000000:\t0x142468ac",
        "0x80000004:\t0x0399e18c",
        "0x80010000:\t0xdeadbeef",
        "Expression 1 + 2 * 3:\t0x00000007\t7",
        "Expression $t0 + 4:\t0x1234567c",
        "Invalid expression: bad",
        "Watchpoint 0: $t0 == 0x12345678",
        "Watchpoint 0 deleted.",
        "No watchpoints.",
        "No watchpoint 99.",
        "Usage: si [N]",
        "Address range 0xdeadbeef.. is outside simulated memory.",
        "Unknown info subcommand 'x'.",
        "Unknown command 'not-a-command'",
        "x - scan N four-byte words from an expression address",
        "HIT GOOD TRAP",
        "Program execution has ended.",
    ]
    for fragment in expected_fragments:
        check(fragment in stdout, f"missing output fragment: {fragment!r}", stdout, stderr)

    check(
        stdout.count("Invalid expression: bad") >= 3,
        "p/x/w did not all report invalid expressions",
        stdout,
        stderr,
    )
    check(
        stdout.count("Usage: info r | info w") >= 1,
        "bare 'info' did not print usage",
        stdout,
        stderr,
    )

    expected_trace = (
        "80000000\t\t\t12\t\t\t12345000\n"
        "80000004\t\t\t12\t\t\t12345678\n"
        "80000008\t\t\t13\t\t\t00000abc\n"
        "8000000c\t\t\t14\t\t\t12345efc\n"
    )
    trace_path = run_dir / "goldentrace.txt"
    check(trace_path.is_file(), "goldentrace.txt was not created")
    actual_trace = trace_path.read_text(encoding="ascii")
    check(actual_trace == expected_trace, "Golden Trace content mismatch", actual_trace, "")

    # 3. EOF must terminate the UI cleanly (no NULL dereference).
    eof_dir = WORK / "eof"
    make_fixtures(eof_dir)
    eof_result = run([str(integration), "test"], cwd=eof_dir, input_bytes=b"si\n")
    check(
        eof_result.returncode == 0,
        "EOF (Ctrl-D) did not exit cleanly",
        eof_result.stdout.decode("utf-8", "replace"),
        eof_result.stderr.decode("utf-8", "replace"),
    )
    eof_trace = (eof_dir / "goldentrace.txt").read_text(encoding="ascii")
    check(
        eof_trace == "80000000\t\t\t12\t\t\t12345000\n",
        "EOF run's Golden Trace is incomplete",
        eof_trace,
        "",
    )

    # 4. A watchpoint trigger must stop si early, and c must not retrigger
    #    immediately after the saved value was updated.
    trigger_dir = WORK / "trigger"
    make_fixtures(trigger_dir)
    trigger_commands = """\
w $t0 == 0x12345678
si 10
info r
c
q
"""
    trigger_result = run(
        [str(integration), "test"],
        cwd=trigger_dir,
        input_bytes=trigger_commands.encode("ascii"),
    )
    trigger_stdout = trigger_result.stdout.decode("utf-8", "replace")
    trigger_stderr = trigger_result.stderr.decode("utf-8", "replace")
    check(
        trigger_result.returncode == 0,
        "watchpoint trigger test exited non-zero",
        trigger_stdout,
        trigger_stderr,
    )
    check(
        "Watchpoint 0 triggered" in trigger_stdout,
        "watchpoint did not trigger",
        trigger_stdout,
        trigger_stderr,
    )
    check(
        "$pc\t\t0x80000008" in trigger_stdout,
        "si did not stop early on the watchpoint",
        trigger_stdout,
        trigger_stderr,
    )
    check(
        "HIT GOOD TRAP" in trigger_stdout,
        "c did not continue to the trap after the trigger",
        trigger_stdout,
        trigger_stderr,
    )
    check(
        trigger_stdout.count("Watchpoint 0 triggered") == 1,
        "watchpoint retriggered without a new value change",
        trigger_stdout,
        trigger_stderr,
    )
    trigger_trace = (trigger_dir / "goldentrace.txt").read_text(encoding="ascii")
    check(
        trigger_trace == expected_trace,
        "trigger run's Golden Trace mismatch",
        trigger_trace,
        "",
    )

    print("C integration test: PASS")
    print("Artifacts: tests/c/.work/")
    print("  golden/goldentrace.txt   (synthetic formatting/filtering test)")
    print("  run/goldentrace.txt      (real CPU command run)")
    print("  trigger/goldentrace.txt  (watchpoint early-stop run)")
    print("  eof/goldentrace.txt      (clean EOF run)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
