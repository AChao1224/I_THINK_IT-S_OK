# C 组任务交付说明：调试命令、Golden Trace 与测试

本文档对应三人分工中 C 负责的部分。代码基于官方 `LoongArch32_Lite`（Level 2）的 TEMU 控制台框架，当前实现和验证都在本地完成。

> 后续说明：B 的表达式与监视点模块已在本仓库后续提交中实现（见
> [`../b/README.md`](../b/README.md)）。本文档中“B 尚未实现/生产版无法链接”
> 的描述是 C 提交时的并行开发状态；C 的回归测试仍使用测试替身，以便命令层
> 可以独立验证。

## 一、已完成的内容

| 内容 | 状态 |
|---|---|
| `si [N]` | 已实现，默认 1 条；非法参数不会退出 TEMU |
| `info r` | 已实现，输出 32 个 GPR 和 PC |
| `info w` | 已接入 B 提供的 `wp_display()` |
| `p EXPR` | 已实现命令层，调用 B 的 `expr()` |
| `x N EXPR` | 已实现；支持带空格的完整表达式，包含地址范围检查 |
| `w EXPR` / `d N` | 已接入 B 的 `wp_add()` / `wp_delete()` |
| 命令解析错误处理 | 已重写；支持多余空格、Tab、EOF、非法整数、未知子命令 |
| Golden Trace | 已实现并接入执行循环；格式与 PPT 示例一致 |
| 测试脚本 | 已实现；含 Golden Trace 单元测试、真实 CPU 集成测试、EOF 测试、监视点提前停止测试 |
| GUI（选做） | 未做，按计划放在必做项全部通过之后 |

`help`、`c`、`q` 保留，其中 `q` 会关闭 Golden Trace 文件，保证缓冲内容落盘。

## 二、涉及文件

### 生产代码

- `temu/include/monitor/golden_trace.h`：Golden Trace 接口。
- `temu/src/monitor/golden_trace.c`：Golden Trace 写入、指令目的寄存器解码、过滤规则。
- `temu/src/monitor/ui.c`：C 的命令层和主循环。
- `temu/src/monitor/cpu-exec.c`：每条指令执行后的 Golden Trace 与监视点钩子。
- `temu/src/monitor/monitor.c`：启动时打开 `goldentrace.txt`。
- `temu/include/monitor/watchpoint.h`：C 命令层依赖的 B 接口契约。
- `temu/src/cpu/reg.c`：统一 32 个 LoongArch 寄存器在 `info r` 中的显示名（补全 `$` 前缀）。
- `Makefile`：`clean` 删除 `goldentrace.txt`，增加 `test-c` 目标。

### 测试代码

- `tests/c/test_golden_trace.c`：Golden Trace 单元测试（合成指令，不依赖 CPU）。
- `tests/c/test_c_integration.py`：命令层 + 真实 CPU + Golden Trace 集成测试。
- `tests/c/mocks/expr_mock.c`：B 的 `expr()` 测试替身。
- `tests/c/mocks/watchpoint_mock.c`：B 的监视点接口测试替身。
- `tests/c/readline_stub/`：测试用无依赖 readline 替身。

测试替身只用于测试，不要加入生产 Makefile。

## 三、命令行为约定

### `si [N]`

- 不带参数时执行 1 条；`N` 为正整数。
- `si 0`、`si abc`、`si 1 extra` 都只打印用法，不退出 TEMU。
- 输入 EOF（Ctrl-D）时主循环结束，不访问空指针。

### `info`

- `info r`：调用现有 `display_reg()`，字节数固定为 32 个通用寄存器加 `$pc`。
- `info w`：调用 B 的 `wp_display()`。无监视点时建议 B 输出 `No watchpoints.`。
- 缺少/错误的子命令只报错，不退出。

### `p EXPR`

- 整个剩余参数作为表达式传给 B 的 `expr()`；因此支持 `p $t0 + 4`、`p ($t0 | 1)` 这类带空格表达式。
- 成功输出：`Expression EXPR:\t0xXXXXXXXX\t<unsigned decimal>`。
- 失败输出 `Invalid expression: ...`，不触发断言退出。B 的 `expr()` 在非法表达式上必须令 `*success = false`，不能 `assert(0)`/`panic`；否则 `p`/`x`/`w` 的错误处理会被绕过。

### `x N EXPR`

- 先读取 `N`，后面全部作为表达式；`N` 上限为 1000000。
- 表达式结果作为虚拟地址，访问内存时取 `address & 0x7fffffff`（LoongArch32 TEMU 清最高位）。
- 输出每个 4 字节字的虚拟地址和值：`0x80000000:\t0x142468ac`。
- 对 `physical_start + N*4 > 128 MiB` 直接报错，不调用会触发断言的 `mem_read()`。
- `N = 0` 合法，输出为空。

### `w EXPR` / `d N`

- 命令层只负责解析和展示；表达式合法性、监视点池和触发逻辑由 B 的 `watchpoint.c` 负责。
- `wp_add()` 返回：`>=0` 成功编号，`-1` 表达式非法，`-2` 监视点池满。
- `wp_delete()` 只删除存在的编号。

### `q` 与 EOF

- `q` 关闭 Golden Trace 文件并退出。
- Ctrl-D/EOF 在没有 `q` 的情况下也会正常退出；Golden Trace 通过 `atexit` 关闭。

## 四、Golden Trace

### 文件与格式

文件名固定为工作目录下的 `goldentrace.txt`，每行三列，列间 3 个 Tab，LF 换行：

```text
PC(8位十六进制)           寄存器编号(2位十进制)        写入值(8位十六进制)
```

示例：

```text
80000000			12			12345000
80000004			12			12345678
```

### 过滤规则

- 只记录会写通用寄存器的指令。
- 分支/跳转不记录（包括 `beq`、`bne`、`blt`、`bge`、`bltu`、`bgeu` 等）。
- Store 指令不记录（`st.w`、`st.b`）。
- `$r0/$zero` 的写入不记录。
- **即使写入值没有变化也记录**。例如 `or $t2,$t0,$t1` 写回和原值相同，仍必须产生一条记录；因此本实现不是对前后寄存器做差分，而是直接按指令编码求目的寄存器。
- 目前解码覆盖 Level 2 的 17 条实验指令（顶层 opcode `0x00` 的算术/移位组、`0x05` 的 `lu12i.w`、`0x07` 的 `pcaddu12i`、`0x0a` 的 load 子组）。若 A 增加集合外指令，需要在 `golden_trace_decode_dest()` 中扩展白名单。

### 接入方式

`monitor.c` 在初始化时调用 `golden_trace_init()`；`cpu-exec.c` 在每条指令执行并完成寄存器写回后调用：

```c
golden_trace_record(trace_pc, trace_instr, trace_gpr);
```

其中 `trace_pc` 是该指令的架构 PC（0x80000000 起），不是清最高位后的物理 PC。

## 五、与 A / B 的集成约定

### 需要 B 提供

在 `watchpoint.c` 中实现 `watchpoint.h` 里的四个函数：

```c
void wp_display(void);
int  wp_add(const char *expression);
bool wp_delete(int no);
bool wp_check_all(void);
```

以及原有的 `init_wp_pool()` 和 `expr()`。`expr()` 必须在非法表达式上返回 `*success = false`，不要用断言终止进程。

`cpu-exec.c` 已在每条指令执行后调用 `wp_check_all()`；返回 `true` 时 CPU 循环会把 `temu_state` 置为 `STOP` 并返回。B 的 `wp_check_all()` 应：

1. 重新求值所有活动监视点；
2. 发现变化时打印触发信息；
3. 更新该监视点保存的旧值（否则下一次 `c` 会立即重复触发）；
4. 返回 `true`。

当前仓库的 `watchpoint.c` 还是脚手架，所以 **生产版 `make run` 在 B 合入前会因为缺少上述函数而链接失败**。这是预期的并行开发接口，不是 C 命令层的错误。C 的回归测试会替换 B 的两个模块，因此可以独立运行。

### 给 A 的提示

- `cpu_exec()` 必须保留 `golden_trace_record()` 和 `wp_check_all()` 两个调用点。
- 每条指令写 GPR 时使用 `reg_w(rd)`（或让寄存器最终值写回 `cpu.gpr[]`）；Golden Trace 取的是指令执行后的寄存器值，不用在每条指令里单独调用 trace。
- 如果 A 增加的新指令不属于 `golden_trace_decode_dest()` 的覆盖范围，需要同步补解码规则。
- 解码器按 `rd = instr[4:0]` 取目的寄存器；Golden Trace 取每条指令执行后的 `cpu.gpr[rd]`，因此 A 只需保证指令按规范写回 GPR，不需要在每个 helper 中额外调用 trace。

## 六、运行测试

### 推荐方式

在 `TEMU` 根目录执行：

```bash
make test-c
```

或直接执行：

```bash
python3 tests/c/test_c_integration.py
# Windows 上可用：py tests/c/test_c_integration.py
```

测试脚本会：

- 自动寻找可用的 C 编译器（支持 `CC` 环境变量）；
- 使用自带的 readline 替身，不依赖 `libreadline`；
- 编译并运行 Golden Trace 单元测试；
- 用真实 CPU 核心和测试替身跑完整命令交互；
- 检查 `goldentrace.txt` 的逐字内容和 EOF 退出行为；
- 用测试替身验证监视点触发后 `si` 提前停止，并且 `c` 不会重复触发。

### 最近一次验证结果

```text
golden_trace_test: PASS
C integration test: PASS
```

测试程序只使用基础框架已有的 `lu12i.w`、`ori`、`or`、`temu_trap`，因此不依赖 A 尚未完成的其余指令。测试程序和 `goldentrace.txt` 位于 `tests/c/.work/`，其中 `run/`、`trigger/`、`golden/`、`eof/` 分别保存各场景的证据；该目录已被 Git 忽略。

## 七、C 这边仍未做的事

- 没有实现 A 的指令执行核心。
- 没有实现 B 的表达式求值和监视点逻辑；仅在测试替身中模拟了接口。
- 没有做 GUI（选做 5 分）。
- 没有把 A/B 的未完成代码补齐；合入后请按上面的接口约定做一次联调，再打项目 tag。
