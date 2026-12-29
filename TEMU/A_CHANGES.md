# A 模块变更记录（LoongArch32 Level 2）

记录人：A（CPU 核心与存储）
提交基线：`20155be`（C 推送的 LoongArch32 TEMU 框架）

## 本次实现范围

LA32 Level 2，27 组随机指令为 `slti`、`srl.w`、`blt`。最终 17 条：

- 14 条必做：`addi.w`、`add.w`、`lu12i.w`、`pcaddu12i`、`or`、`ori`、`andi`、`xor`、`beq`、`bne`、`st.w`、`ld.w`、`st.b`、`ld.b`
- 3 条随机：`slti`、`srl.w`、`blt`

## 指令实现

| 指令 | 编码/分派位置 | 语义要点 |
|---|---|---|
| `addi.w` | top10 `0x00a`，2RI12 | `GR[rd] = GR[rj] + sext(si12)`，32 位回绕 |
| `add.w` | 3R opcode17 `0x20` | `GR[rd] = GR[rj] + GR[rk]` |
| `lu12i.w` | top6 `0x05`，1RI20 | `GR[rd] = si20 << 12`（按 32 位位模式） |
| `pcaddu12i` | top6 `0x07`，1RI20 | `GR[rd] = PC + (si20 << 12)`，PC 取当前指令地址 |
| `or` | 3R opcode17 `0x2a` | 按位或 |
| `ori` | top10 `0x00e`，2RI12 | 零扩展 `ui12` 后按位或 |
| `andi` | top10 `0x00d`，2RI12 | 零扩展 `ui12` 后按位与 |
| `xor` | 3R opcode17 `0x2b` | 按位异或 |
| `slti` | top10 `0x008`，2RI12 | 有符号比较 `GR[rj] < sext(si12)`，结果 0/1 |
| `srl.w` | 3R opcode17 `0x2f` | 逻辑右移，移位量取 `rk[4:0]` |
| `beq` | top6 `0x16`，2RI16 | `rj == rd` 时跳到 `PC + sext(si16) << 2` |
| `bne` | top6 `0x17`，2RI16 | `rj != rd` 时跳转 |
| `blt` | top6 `0x18`，2RI16 | 有符号比较 `rj < rd` 时跳转 |
| `ld.w` | top10 `0x0a2`，2RI12 | 有效地址 = `GR[rj] + sext(si12)`，清最高位映射物理地址后读 4 字节 |
| `ld.b` | top10 `0x0a0`，2RI12 | 读 1 字节并符号扩展为 32 位 |
| `st.w` | top10 `0x0a6`，2RI12 | 有效地址同 load，写 4 字节 |
| `st.b` | top10 `0x0a4`，2RI12 | 取 `GR[rd]` 低 8 位写入 1 字节 |

说明：

- `r0` 的写入统一由 `reg_write()` 忽略，读 `r0` 恒为 0。
- `beq`/`bne`/`blt` 的立即数字段为 `instr[25:10]` 的 16 位有符号数，左移 2 位后加到当前指令 PC。
- `cpu_exec()` 在 `exec()` 返回后固定执行 `cpu.pc += 4`，因此分支 helper 把 `cpu.pc` 设为 `target - 4` 以补偿。
- `ld/st` 使用 `addr & 0x7fffffff` 做 LA32 直接映射，与 C 的 `x` 命令一致。
- `pcaddu12i` 使用 `cpu.pc`（架构 PC，0x80000000 起），不是清最高位后的物理 PC。

## 修改的文件

- `TEMU/temu/src/cpu/exec.c`
  - 修复 `make_group` 中 `item54, item54` 的笔误为 `item54, item55`。
  - 增加 `_load_store_esc` 及 2RI12 load/store 分派表。
  - 在 3R 组加入 `add.w`、`xor`、`srl.w`。
  - 在 top6 分派表加入 `pcaddu12i`、load/store 组、`beq`、`bne`、`blt`。
  - 在二级分派表加入 `slti`、`addi.w`、`andi`。
- `TEMU/temu/src/cpu/3r-type.c` / `include/cpu/3r-type.h`
  - 修复 `op_src2->imm` 应写 `op_src2->reg` 的笔误。
  - 实现 `add.w`、`xor`、`srl.w`，`or` 改为使用 `reg_write`。
- `TEMU/temu/src/cpu/i12-type.c` / `include/cpu/i12-type.h`
  - 实现 `addi.w`、`andi`、`slti`。
  - 实现 `ld.w`、`ld.b`、`st.w`、`st.b`。
  - `ori` 改为 `reg_write`，统一符号扩展/零扩展处理。
- `TEMU/temu/src/cpu/i20-type.c` / `include/cpu/i20-type.h`
  - 实现 `pcaddu12i`，`lu12i.w` 改用 `reg_write`。
- `TEMU/temu/src/cpu/special.c` / `include/cpu/special.h`
  - 增加 `beq`、`bne`、`blt` 分支指令和目标 PC 处理。
- `TEMU/temu/include/cpu/reg.h`
  - 增加 `reg_write()`；写 `r0` 直接丢弃，防止破坏恒零寄存器。
- `TEMU/temu/src/monitor/monitor.c`
  - `argv[1]` 缺失时给出默认字符串，避免越界。
  - `inst.bin` 读取后补 `fclose`，并检查 `inst.bin`/`data.bin` 大小不超过内存。
  - `restart()` 先清零 `cpu` 寄存器/PC 状态。
- `TEMU/temu/src/memory/dram.c`
  - `dram_read()`/`dram_write()` 改用 `memcpy`，避免未对齐 32 位指针访问。
- `TEMU/loongarch_sc/convert.c`
  - 修复 `malloc` 未初始化后 `strcat` 的未定义行为，改为固定缓冲区 + `snprintf`，并检查参数个数。
- `TEMU/Makefile`
  - 增加 `test-a` 目标。
- 新增 `TEMU/tests/a/test_la32_cpu.py`
  - 用 C 提供的 mock 和 readline stub 编译真实 CPU 核心，运行 17 条指令及分支跳转/不跳转、符号扩展、字节截断测试。
- 新增 `TEMU/tests/a/.gitignore`，忽略 `.work/`。

## 运行验证

在 `TEMU` 目录运行：

```text
python tests/c/test_c_integration.py   -> golden_trace_test: PASS; C integration test: PASS
python tests/a/test_la32_cpu.py        -> LA32 CPU regression test: PASS
```

（本次使用 `D:\x86_64-8.1.0-release-posix-seh-rt_v6-rev0\mingw64\bin\gcc.EXE` 编译。）

## 给 B/C 的接口提醒

- `cpu_exec()` 中的 `golden_trace_record()` 和 `wp_check_all()` 调用点保持不变。
- B 的 `expr.c` / `watchpoint.c` 已由后续提交 `490073c` 实现；生产版可以使用真实 B 模块链接。A 的回归测试为了独立验证 CPU，仍使用 `tests/c/mocks/`。
- Golden Trace 目前由 C 负责，LA32 解码已覆盖这 17 条指令；A 未改 `golden_trace.c`。
- 若后续新增 17 条之外的指令，请同步补充 `golden_trace_decode_dest()` 白名单。

## 审核后补修（2026-12-29）

- `special.c`：分支偏移由 `simm16 << 2` 改为 `simm16 * 4`，避免负数左移的未定义行为。
- `tests/a/test_la32_cpu.py`：
  - 补上 3R `or` 的独立定向用例；
  - 增加负 `pcaddu12i` 立即数、负偏移 `ld.w`/`st.w`、负偏移分支循环回跳用例；
  - 导入 C 测试辅助代码时设置 `sys.dont_write_bytecode = True`，不再生成 `tests/c/__pycache__`。
- `Makefile`：`clean` 增加 `tests/a/.work` 和测试 `__pycache__` 清理。
- `TEMU/.gitignore`：忽略 Python 缓存。
- 已核对教师发布的 `随机指令分配（魏继增老师班级）.docx`：第 27 组为 `Level2（LA32）`，随机指令为 `slti srl.w blt`，与实现一致。
- B 的 `expr.c` / `watchpoint.c` 已由提交 `490073c` 合入，生产版现在可以使用真实的 B 模块完整链接。
