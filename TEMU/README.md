# 1. TEMU工程目录介绍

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

# 3. C 负责的调试命令与 Golden Trace

- 调试命令：`si [N]`、`info r`、`info w`、`p EXPR`、`x N EXPR`、`w EXPR`、`d N`。
- Golden Trace 输出：运行目录下的 `goldentrace.txt`；每条指令一行，记录 PC、写寄存器编号和写入值，过滤分支与 Store 指令。
- 详细接口、与 A/B 的集成约定以及测试方法见 [`tests/c/README.md`](tests/c/README.md)。
- 运行 C 的回归测试：在 TEMU 根目录执行 `make test-c`（或 `python3 tests/c/test_c_integration.py`）。
- 注意：C 的测试用测试替身模拟 B 的表达式和监视点模块；生产版 `make run` 需要等 B 按 `tests/c/README.md` 中的接口实现 `expr()` 和 `wp_*` 函数后才能完整链接。
