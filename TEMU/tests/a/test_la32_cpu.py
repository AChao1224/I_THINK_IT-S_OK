#!/usr/bin/env python3
"""Regression test for A's LoongArch32 CPU subset.

The production TEMU links B's expression/watchpoint modules, which are not
available while A works in parallel.  This test reuses C's test doubles and
readline stub to compile the real CPU core and run an LA32 program that
exercises all 14 required instructions plus group 27's random instructions
(slti, srl.w, blt).
"""

from __future__ import annotations

import importlib.util
import re
import shutil
import struct
import sys
from pathlib import Path

# Do not leave tests/c/__pycache__ in the repository when importing C's helper.
sys.dont_write_bytecode = True

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]  # .../TEMU

# Reuse C's compiler discovery / compile helper without duplicating it.
spec = importlib.util.spec_from_file_location(
    "c_integration_test", ROOT / "tests" / "c" / "test_c_integration.py"
)
ctest = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ctest)

WORK = HERE / ".work"

# Register numbers used by the test program.
ZERO, RA, TP, SP = 0, 1, 2, 3
A0, A1, A2, A3, A4, A5, A6, A7 = 4, 5, 6, 7, 8, 9, 10, 11
T0, T1, T2, T3, T4, T5, T6, T7, T8 = 12, 13, 14, 15, 16, 17, 18, 19, 20
X, FP = 21, 22
S0, S1, S2, S3, S4, S5, S6, S7, S8 = 23, 24, 25, 26, 27, 28, 29, 30, 31

# LA32 encoders.
def lu12i(rd, si20):
    return (0x05 << 26) | ((si20 & 0xFFFFF) << 5) | rd


def pcaddu12i(rd, si20):
    return (0x07 << 26) | ((si20 & 0xFFFFF) << 5) | rd


def i12(op10, rd, rj, imm12):
    return (op10 << 22) | ((imm12 & 0xFFF) << 10) | (rj << 5) | rd


def r3(op17, rd, rj, rk):
    return (op17 << 15) | (rk << 10) | (rj << 5) | rd


def branch(op6, rj, rd, off_words):
    return (op6 << 26) | ((off_words & 0xFFFF) << 10) | (rj << 5) | rd


def ldst(sub, rd, rj, imm12=0):
    return (0x0A << 26) | (sub << 22) | ((imm12 & 0xFFF) << 10) | (rj << 5) | rd


def build_program():
    prog = []
    labels = {}

    def emit(word, label=None):
        if label:
            labels[label] = len(prog)
        prog.append(word)

    emit(lu12i(A0, 0x80010))                 # base = 0x80010000
    emit(i12(0x00E, ZERO, ZERO, 0xFFF))      # ori r0,r0,0xfff: must be ignored
    emit(i12(0x00E, T0, ZERO, 0x123))        # t0 = 0x123
    emit(i12(0x00A, T1, T0, 0x10))           # addi.w t1,t0,0x10 -> 0x133
    emit(i12(0x00A, T2, ZERO, 0xFFF))        # addi.w t2,r0,-1 -> 0xffffffff
    emit(r3(0x20, T3, T0, T1))               # add.w t3,t0,t1 -> 0x256
    emit(i12(0x00E, T4, ZERO, 0x0F0))        # t4 = 0xf0
    emit(r3(0x2A, A7, T0, T4))               # or a7,t0,t4 -> 0x1f3
    emit(i12(0x00D, T5, T0, 0x0FF))          # andi t5,t0,0xff -> 0x23
    emit(i12(0x00E, T6, ZERO, 0x0F0))        # t6 = 0xf0
    emit(r3(0x2B, T7, T0, T6))               # xor t7,t0,t6 -> 0x1d3
    emit(i12(0x008, S0, T2, 0))              # slti s0,t2,0 -> 1
    emit(i12(0x00E, S2, ZERO, 3))            # s2 = 3
    emit(r3(0x2F, S1, T2, S2))               # srl.w s1,t2,s2 -> 0x1fffffff
    pc_idx = len(prog)
    emit(pcaddu12i(T8, 1))                   # t8 = pc + 0x1000
    pc_idx_neg = len(prog)
    emit(pcaddu12i(TP, -1))                  # tp = pc - 0x1000
    emit(ldst(2, A1, A0, 0))                 # ld.w a1,0(a0) -> 0x11223344
    emit(ldst(0, A2, A0, 4))                 # ld.b a2,4(a0) -> 0xffffff80
    emit(ldst(6, T0, A0, 8))                 # st.w t0,8(a0)
    emit(ldst(4, T1, A0, 12))                # st.b t1,12(a0)
    emit(ldst(2, A3, A0, 8))                 # ld.w a3,8(a0) -> 0x123
    emit(ldst(2, A4, A0, 12))                # ld.w a4,12(a0) -> 0x33

    # Negative load/store offsets: x = 0x80010008, -4(x) = data[4].
    emit(lu12i(X, 0x80010))                  # x = 0x80010000
    emit(i12(0x00E, X, X, 8))                # x = 0x80010008
    emit(ldst(6, T0, X, -4))                 # st.w t0,-4(x)
    emit(ldst(2, RA, X, -4))                 # ld.w ra,-4(x) -> 0x123

    # beq taken: skip the BAD store into s3.
    b = len(prog)
    emit(branch(0x16, T0, T0, 2), "beq")
    emit(i12(0x00E, S3, ZERO, 0xBAD))
    emit(i12(0x00E, S4, ZERO, 0x111))

    # bne not taken: execute both stores.
    emit(branch(0x17, T0, T0, 2), "bne")
    emit(i12(0x00E, S5, ZERO, 0x222))
    emit(i12(0x00E, S6, ZERO, 0x333))

    # blt taken: -1 < 0x123.
    emit(branch(0x18, T2, T0, 2), "blt_taken")
    emit(i12(0x00E, S7, ZERO, 0xBAD))
    emit(i12(0x00E, S8, ZERO, 0x444))

    # blt not taken: 0x123 < -1 is false.
    emit(branch(0x18, T0, T2, 2), "blt_not_taken")
    emit(i12(0x00E, A5, ZERO, 0x555))
    emit(i12(0x00E, A6, ZERO, 0x666))

    # Negative branch offset: loop fp=3 down to 0 with bne -1.
    emit(i12(0x00E, FP, ZERO, 3))
    loop_start = len(prog)
    emit(i12(0x00A, FP, FP, 0xFFF))         # addi.w fp,fp,-1
    emit(branch(0x17, FP, ZERO, -1))        # bne fp,zero,loop_start

    emit(0x80000000)                         # TEMU trap
    return prog, labels, pc_idx, pc_idx_neg


def main():
    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)

    compiler, compiler_flags = ctest.find_toolchain()
    print("compiler:", " ".join(compiler))
    print("compiler flags:", " ".join(compiler_flags) or "(defaults)")

    include_flags = [
        "-I", str(ROOT / "temu" / "include"),
        "-I", str(ROOT / "temu" / "include" / "cpu"),
        "-I", str(ROOT / "temu" / "include" / "memory"),
        "-I", str(ROOT / "temu" / "include" / "monitor"),
        "-I", str(ROOT / "tests" / "c" / "readline_stub"),
        "-I", str(ROOT / "tests" / "c" / "mocks"),
    ]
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
        ROOT / "tests" / "c" / "mocks" / "expr_mock.c",
        ROOT / "tests" / "c" / "mocks" / "watchpoint_mock.c",
        ROOT / "tests" / "c" / "readline_stub" / "readline_stub.c",
    ]
    exe = WORK / ("la32_cpu_test.exe" if sys.platform == "win32" else "la32_cpu_test")
    ctest.compile_binary(
        compiler,
        compiler_flags + include_flags,
        [str(p) for p in real_sources],
        exe,
    )

    prog, labels, pc_idx, pc_idx_neg = build_program()
    run_dir = WORK / "run"
    run_dir.mkdir()
    (run_dir / "inst.bin").write_bytes(b"".join(struct.pack("<I", w) for w in prog))
    data = bytearray(16)
    data[0:4] = struct.pack("<I", 0x11223344)
    data[4] = 0x80
    (run_dir / "data.bin").write_bytes(bytes(data))

    commands = "c\ninfo r\nx 4 0x80010000\nq\n"
    result = ctest.run([str(exe), "test"], cwd=run_dir, input_bytes=commands.encode("ascii"))
    out = result.stdout.decode("utf-8", "replace")
    err = result.stderr.decode("utf-8", "replace")
    if result.returncode != 0:
        print(out)
        print(err, file=sys.stderr)
        raise SystemExit("TEMU exited with %d" % result.returncode)
    if "invalid opcode" in out or "ERROR" in err:
        print(out)
        print(err, file=sys.stderr)
        raise SystemExit("unexpected TEMU error")

    regs = {}
    for line in out.splitlines():
        m = re.match(r"^\s*(\$\S+)\s+0x([0-9a-fA-F]{8})\b", line)
        if m:
            regs[m.group(1)] = int(m.group(2), 16)

    mem = {}
    for m in re.finditer(r"0x([0-9a-fA-F]{8}):\s*0x([0-9a-fA-F]{8})", out):
        mem[int(m.group(1), 16)] = int(m.group(2), 16)

    expected_regs = {
        "$zero": 0,
        "$a0": 0x80010000,
        "$a1": 0x11223344,
        "$a2": 0xFFFFFF80,
        "$a3": 0x123,
        "$a4": 0x33,
        "$a5": 0x555,
        "$a6": 0x666,
        "$a7": 0x1F3,
        "$ra": 0x123,
        "$tp": 0x80000000 + pc_idx_neg * 4 - 0x1000,
        "$x": 0x80010008,
        "$fp": 0,
        "$t0": 0x123,
        "$t1": 0x133,
        "$t2": 0xFFFFFFFF,
        "$t3": 0x256,
        "$t4": 0xF0,
        "$t5": 0x23,
        "$t6": 0xF0,
        "$t7": 0x1D3,
        "$t8": 0x80000000 + pc_idx * 4 + 0x1000,
        "$s0": 1,
        "$s1": 0x1FFFFFFF,
        "$s2": 3,
        "$s3": 0,
        "$s4": 0x111,
        "$s5": 0x222,
        "$s6": 0x333,
        "$s7": 0,
        "$s8": 0x444,
    }
    for name, want in expected_regs.items():
        got = regs.get(name)
        if got != want:
            print(out)
            raise SystemExit("%s: expected 0x%08x, got %s" % (name, want, got))

    if mem.get(0x80010004) != 0x123:
        print(out)
        raise SystemExit("negative-offset st.w result mismatch: %s" % mem)
    if mem.get(0x80010008) != 0x123:
        print(out)
        raise SystemExit("st.w result mismatch: %s" % mem)
    if mem.get(0x8001000C) != 0x33:
        print(out)
        raise SystemExit("st.b result mismatch: %s" % mem)
    if "HIT GOOD TRAP" not in out:
        print(out)
        raise SystemExit("program did not reach TEMU trap")

    print("LA32 CPU regression test: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
