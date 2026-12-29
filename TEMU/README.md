# 1. TEMU工程目录介绍

> 本组：第 27 组；目标 ISA：LoongArch32 Level 2；随机指令：`slti`、`srl.w`、`blt`（已按教师发布的随机指令分配表核对）。

· 目录结构：

	+--loongarch_sc/        	: 测试程序目录
   	|        
   	|--temu/		        	: temu源程序目录
  	|
   	|--Makefile			        : make脚本

· 目录"loongarch_sc"用于保存测试程序，并对其进行编译，包含build和src文件夹，convert.c，default.ld， Makefile文件。
目前测试程序仅支持汇编形式。

# 2. TEMU的使用步骤

· (1). 在终端进入目录”loongarch_sc“，输入“make”，编译测试程序。此时，在TEMU工程根目录下生成两个可加载的二进制文件“inst.bin”和“data.bin”，分别对应测试程序的指令段和数据段。

· (2). 在终端退回TEMU工程根目录，输入“make run”，编译temu指令集仿真器并启动。

· (3). 如果需要重新编译测试程序和temu仿真器源代码，请在TEMU工程根目录下输入“make clean”，然后重复前两步。

· (4). 如果只想编译temu仿真器源代码，请在TEMU工程根目录下输入“make clean-temu”，然后再输入“make run”即可。

# 3. 调试命令、表达式、监视点与 Golden Trace

- 调试命令：`si [N]`、`info r`、`info w`、`p EXPR`、`x N EXPR`、`w EXPR`、`d N`。
- 表达式（B）：十进制/十六进制、`$寄存器`、算术、比较、逻辑和括号；非法表达式与除零返回错误，不会触发断言。语法与语义见 [`tests/b/README.md`](tests/b/README.md)。
- 监视点（B）：32 个槽位，`w EXPR` 新增、`info w` 查看、`d N` 删除；触发时打印所有变化项并暂停，保存值会更新，继续执行不会重复触发。
- Golden Trace 输出：运行目录下的 `goldentrace.txt`；每条指令一行，记录 PC、写寄存器编号和写入值，过滤分支与 Store 指令。
- 详细接口、与 A/B 的集成约定以及测试方法见 [`tests/b/README.md`](tests/b/README.md)、[`tests/c/README.md`](tests/c/README.md)。
- 运行 B 的回归测试：在 TEMU 根目录执行 `make test-b`（或 `python3 tests/b/test_b_integration.py`）。
- 运行 C 的回归测试：`make test-c`（或 `python3 tests/c/test_c_integration.py`）。C 的测试用测试替身替换 B 的两个模块，仍可独立回归命令层与 Golden Trace。
- 运行 A 的回归测试：`make test-a`（或 `python3 tests/a/test_la32_cpu.py`）。
- B 的真实 `expr()` / `wp_*` 已接入生产代码，生产版 `make run` 可直接链接（Linux 需要安装 libreadline）。
- B 模块的变更记录见 [`B_CHANGES.md`](B_CHANGES.md)。
