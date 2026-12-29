# B 模块测试与使用说明（表达式 / 监视点）

本目录对应三人分工中 B 负责的部分：调试器表达式求值与监视点。实现说明和
语义细节见 [`../../B_CHANGES.md`](../../B_CHANGES.md)。

## 一、接口

```c
/* expr.h */
bool eval_expr(const char *expression, uint32_t *value);
uint32_t expr(char *expression, bool *success);

/* watchpoint.h */
void init_wp_pool(void);
void wp_display(void);
int  wp_add(const char *expression);
bool wp_delete(int no);
bool wp_check_all(void);
```

- `eval_expr()` 是统一求值入口；`p`、`x`、`w` 都复用它。
- `expr()` 是框架原始接口，`*success` 在非法输入时为 `false`，返回值不作数。
- `wp_add()`：`>=0` 新监视点编号，`-1` 表达式非法，`-2` 池已满。
- `wp_display()`：无监视点时输出 `No watchpoints.`。
- `wp_delete()`：只有编号存在时才返回 `true`。
- `wp_check_all()`：每条指令退休后调用；打印所有变化的监视点、更新保存值，
  任一变化返回 `true`。CPU 循环负责置 `STOP`。

## 二、表达式语法

- 十进制、`0x`/`0X` 十六进制；常数按 32 位回绕。
- 寄存器：`$zero`、`$ra`、`$tp`、`$sp`、`$a0`-`$a7`、`$t0`-`$t8`、`$x`、
  `$fp`、`$s0`-`$s8`，以及 `$0`-`$31`、`$r0`-`$r31`、`$u0`、`$s9`、`$pc`；
  大小写不敏感。
- 运算符（按 C 优先级从高到低）：一元 `+ - ! ~`；`* / %`；`+ -`；`<< >>`；
  `< <= > >=`；`== !=`；`&`；`^`；`|`；`&&`；`||`；括号。
- 全部按 `uint32_t` 运算；比较和移位按无符号语义；移位量 >=32 结果为 0。
- `&&`/`||` 短路。比如 `1 || 1 / 0` 合法且结果为 1，`0 || 1 / 0` 非法。
- 非法字符、未知寄存器、括号不匹配、除零、空表达式、多余 token 都返回错误，
  不触发断言。

## 三、监视点行为

- 32 个槽位，编号 0–31；删除后的槽位会被后续 `w` 复用。
- `w EXPR` 在添加时立即求值并保存旧值；之后的 `si`/`c` 每条指令退休后检查。
- 同时变化的多个监视点会全部打印，例如：

  ```text
  Watchpoint 0 triggered: $t0 (0x00000000 -> 0x12345000)
  Watchpoint 1 triggered: $t0 + 1 (0x00000001 -> 0x12345001)
  ```

  然后 CPU 只停一次。
- 触发后保存值已更新，因此新的 `c` 不会因为同一次变化重复触发。
- `w $pc == 0x80000010` 可当作断点使用。

## 四、运行测试

在 `TEMU` 根目录：

```bash
make test-b
# 或者
python3 tests/b/test_b_integration.py
```

集成测试会用真实的 B 模块、真实 CPU、C 的命令层和 `tests/c/readline_stub`
编译一个 TEMU，然后依次运行：

| 场景 | 覆盖内容 |
|---|---|
| `expressions` | `p` 的算术/回绕/寄存器/比较/逻辑、非法表达式、除零；`x` 复用表达式；`w`/`info w`/`d` 的正常与错误参数 |
| `trigger_once` | 单个监视点触发、`si` 提前停止、`c` 继续到 trap、不会重复触发 |
| `trigger_all` | 同一条指令变化两个监视点，两条都打印且只停一次 |
| `pool_full` | 第 33 个监视点报告无空槽 |

测试产物（命令、stdout、`inst.bin`/`data.bin`）保存在 `tests/b/.work/`，
该目录已被 Git 忽略。

`make test-b` 会先编译运行 C 单元测试，再运行命令级集成测试。也可以单独编译运行：

```bash
gcc -std=gnu99 -Wall -Werror \
    -I temu/include -I temu/include/cpu -I temu/include/memory \
    -I temu/include/monitor \
    tests/b/test_expr_watchpoint.c temu/src/monitor/expr.c \
    temu/src/monitor/watchpoint.c temu/src/cpu/reg.c \
    -o tests/b/test_expr_watchpoint
tests/b/test_expr_watchpoint
```

预期输出末尾为 `B unit test: PASS`。

## 五、与 A / C 的接口

- A 的 `cpu-exec.c` 已经在每条指令退休后调用 `wp_check_all()`，无需改动。
- C 的 `ui.c` 已经调用 `expr()`、`wp_display()`、`wp_add()`、`wp_delete()`，
  无需改动。
- C 的回归测试继续使用 `tests/c/mocks/` 中的 `expr`/`watchpoint` 替身；
  B 的集成测试走真实实现。生产版 `make run` 现在可以直接链接。
