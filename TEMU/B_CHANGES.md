# B 模块变更记录（表达式与监视点）

记录人：B（表达式与监视点）
实现基线：`7b5583e`（A 完成 CPU 核心、C 完成命令层与 Golden Trace 之后）

## 实现范围

- `temu/src/monitor/expr.c`、`temu/include/monitor/expr.h`
  - 手写词法分析 + 递归下降求值，替换原来的 POSIX regex 脚手架。
  - 提供统一的 `bool eval_expr(const char *, uint32_t *)`，并保留框架原有的
    `uint32_t expr(char *, bool *)` 兼容接口；`p`、`x`、`w` 共用同一份实现。
- `temu/src/monitor/watchpoint.c`、`temu/include/monitor/watchpoint.h`
  - 32 个监视点槽位，`head`（活动）与 `free_`（空闲）两个链表。
  - `init_wp_pool`、`wp_add`、`wp_display`、`wp_delete`、`wp_check_all`。
- `temu/tests/b/`：B 的单元测试、命令级集成测试和说明。
- `TEMU/Makefile`：增加 `test-b` 目标，`clean` 同时清理 `tests/b/.work`。
- 未修改 A 的 `cpu-exec.c`、C 的 `ui.c` 和 `golden_trace.c`；接口沿用 C 已经
  写好的 `expr()` / `wp_*` 约定。

## 表达式语法与语义

支持的 token：

- 十进制整数、`0x`/`0X` 十六进制整数；常数按 32 位回绕
  （例如 `0x100000000` 求值为 0）。
- `$zero`、`$ra`、`$tp`、`$sp`、`$a0`-`$a7`、`$t0`-`$t8`、`$x`、`$fp`、
  `$s0`-`$s8`，以及 `$0`-`$31`、`$r0`-`$r31`、`$u0`、`$s9`、`$pc`。
  名字大小写不敏感。
- 运算符按 C 优先级：

  ```text
  ||                                  (最低)
  &&
  |
  ^
  &
  ==  !=
  <  <=  >  >=
  <<  >>
  +  -
  *  /  %
  一元 + - ! ~
  ( ... )  / 整数 / 寄存器              (最高)
  ```

- 所有运算统一为 `uint32_t`，加减乘与常数解析按 2^32 回绕。
- 关系比较、移位按无符号 32 位处理；移位量 >= 32 时结果为 0（避免 C 的
  未定义行为）。
- `&&`、`||` 短路：右侧仍然做语法检查，但不求值，因此
  `1 || 1 / 0` 合法且结果为 1，`0 && 1 / 0` 合法且结果为 0；
  `0 || 1 / 0` 与 `1 && 1 / 0` 仍然报错。
- `/`、`%` 的除数为 0 时返回错误。
- 括号不匹配、非法字符、非法寄存器、多余 token、空表达式都返回错误；
  全部通过返回值报告，不调用 `assert`/`panic`。
- 表达式长度上限 4096 字节、token 上限 512 个，超过时按非法表达式处理，
  避免用户输入导致栈溢出或无限递归。

## 监视点语义

- 编号固定为 0–31（对应池下标）。`wp_add` 成功返回编号，表达式非法返回
  `-1`，32 个槽位用尽返回 `-2`。
- `wp_add` 先求值一次并把当前值存为 `old_value`；表达式字符串会复制保存，
  调用者之后修改原缓冲区不影响监视点。
- 活动链表按编号升序维护，`info w` 输出顺序稳定；无活动监视点时输出
  `No watchpoints.`。
- `wp_delete` 只删除存在的编号，删除后节点回到空闲链表，可被后续 `w` 复用。
- `wp_check_all` 在每条指令退休后由 `cpu-exec.c` 调用：
  1. 重新求值所有活动监视点；
  2. 对每个值发生变化的监视点打印
     `Watchpoint N triggered: EXPR (0xOLD -> 0xNEW)`；
  3. 更新该监视点的 `old_value`；
  4. 任一项变化就返回 `true`，CPU 循环据此置 `STOP` 并返回。
- 多个监视点在同一条指令同时变化时，会全部打印后再只停一次。
- 触发后保存值已经更新，用户直接 `c` 不会因为同一个变化再次停下。
- `w $pc == ADDR` 可作为断点使用（`$pc` 在表达式里可读）。

## 新增/修改文件

- `TEMU/B_CHANGES.md`（本文件）
- `TEMU/temu/include/monitor/expr.h`
- `TEMU/temu/include/monitor/watchpoint.h`
- `TEMU/temu/src/monitor/expr.c`
- `TEMU/temu/src/monitor/watchpoint.c`
- `TEMU/tests/b/README.md`
- `TEMU/tests/b/test_expr_watchpoint.c`
- `TEMU/tests/b/test_b_integration.py`
- `TEMU/tests/b/.gitignore`
- `TEMU/Makefile`
- `TEMU/README.md`（补充 B 模块与测试入口）

## 验证

在 `TEMU` 根目录：

```text
python tests/b/test_b_integration.py  -> B integration test: PASS
python tests/c/test_c_integration.py  -> golden_trace_test: PASS; C integration test: PASS
python tests/a/test_la32_cpu.py       -> LA32 CPU regression test: PASS
```

B 单元测试（需要本机 C 编译器）：

```text
gcc -std=gnu99 -Wall -Werror \
    -I temu/include -I temu/include/cpu -I temu/include/memory \
    -I temu/include/monitor \
    tests/b/test_expr_watchpoint.c temu/src/monitor/expr.c \
    temu/src/monitor/watchpoint.c temu/src/cpu/reg.c \
    -o tests/b/.work/test_expr_watchpoint
tests/b/.work/test_expr_watchpoint    -> B unit test: PASS
```

`tests/b/test_b_integration.py` 使用真实的 `expr.c`/`watchpoint.c`、真实 CPU
核心、C 的命令层，只把 readline 替换为 `tests/c/readline_stub`，不依赖
LoongArch 交叉工具链。

## 给 A/C 的接口说明

- `expr.h` 新增 `eval_expr()` 与 `init_regex()` 声明；`expr()` 的签名和行为
  保持不变，C 的 `ui.c` 无需修改。
- `watchpoint.h` 的 `wp_display`、`wp_add`、`wp_delete`、`wp_check_all`
  签名与 C 的接口契约一致；新增的是 `init_wp_pool` 声明和 `WP` 内部字段。
- 生产版现在可以直接链接；C 的回归测试继续使用 `tests/c/mocks/` 中的替身，
  两条路径互不依赖。
- 如果后续课程 PDF 对表达式优先级或比较语义有额外规定，只需调整
  `expr.c` 中的解析层；`watchpoint.c` 和命令层不用动。

## 审核后补修（2026-12-29）

- 修复 `$ra` 被误判为数字寄存器的问题：`parse_register_name()` 现在只有在
  `r` 后面的字符全部是数字时才走 `$rN` 路径，`$ra` 会继续回退到别名表。
- `tests/b/test_expr_watchpoint.c` 增加 `$ra`、`$RA`、`$r1`、`$ra + 4` 用例。
- `tests/b/test_b_integration.py` 增加 `p $ra` 命令级用例。
- `make test-b` 现在会先编译运行 `test_expr_watchpoint.c` 单元测试，再运行
  命令级集成测试；`tests/b/README.md` 同步说明。
- 更新 `A_CHANGES.md`、`tests/c/README.md` 中仍把 B 描述为“未实现/无法链接”的
  历史文字；当前生产版已可使用真实 B 模块链接。
