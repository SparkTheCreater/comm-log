# comm-log

面向嵌入式与跨平台场景（Linux / macOS / Windows）的轻量级日志组件。提供 C 接口和静态库，支持异步写入、单目录按天文件、容量优先清理、按天保留、主动调用栈回溯与异常崩溃捕获。业务代码使用 `LOG_INFO` / `LOG_ERROR` / `LOG_BACKTRACE` 等宏即可，建议在程序启动早期完成初始化。

## 构建

```bash
make
```

产物是当前目录下的 `libcomm_log.a`（已加入 `.gitignore`）。默认开启 `-funwind-tables -fasynchronous-unwind-tables` 以保证调用栈回溯可靠。交叉编译时替换编译器和归档工具：

```bash
make CXX=aarch64-linux-gnu-g++ AR=aarch64-linux-gnu-ar
```

运行内置测试：

```bash
make test
```

链接业务程序时：
- Linux：`-Iinclude -L. -lcomm_log -lpthread -ldl`（建议加上 `-rdynamic` 以便运行时解析非静态符号）
- macOS：`-Iinclude -L. -lcomm_log -lpthread`
- Windows：链接 `dbghelp`（编译 `src/*.cpp` 并包含 `include/`）

## 功能

- 分级日志：TRACE / DEBUG / INFO / WARN / ERROR / FATAL
- 异步写入：阻塞队列，队列满时等待，不丢日志
- 单目录按天文件：`YYYY-MM-DD.log`，容量限制启用时超过约十分之一总容量切换为 `.001.log` 等分片
- 空间管理：先按保留天数清理，再按总容量删除最老文件
- FATAL 保护：附加当前线程调用栈并同步落盘后 `abort`（避免与崩溃处理器重复输出）
- 主动栈回溯：`LOG_BACKTRACE(tag)` / `comm_log_dump_backtrace` 采集并输出当前线程调用栈（WARN 级别，未初始化时回退到 `stderr`）
- 异常崩溃捕获（Linux / macOS / Windows）：初始化时自动安装信号或未处理异常处理器，将崩溃栈写入 `crash.log`（支持 `2MB` 轮转）：
  - Linux：`SIGSEGV` / `SIGABRT` / `SIGBUS` / `SIGFPE` / `SIGILL`，异步信号安全路径 + 128 KB 静态 `sigaltstack`，输出 ELF 模块偏移、Build-ID 与 `addr2line` 离线解析提示；支持 `libunwind`（`-DCOMM_LOG_UNWINDER_LIBUNWIND`）、GCC `_Unwind_Backtrace`（`-DCOMM_LOG_UNWINDER_GCC`）与 glibc `backtrace`
  - macOS：异步信号安全信号捕获 + `sigaltstack`，输出 Mach-O 模块偏移、UUID 与 `atos` 离线解析提示
  - Windows：`SetUnhandledExceptionFilter` + `CaptureStackBackTrace` + `DbgHelp` 符号/行号解析
  - 可通过 `comm_log_set_crash_handler_enabled(0)` 关闭（支持在初始化前后调用）
- 对外接口：`include/comm_log_api.h`，宏在 `include/comm_log.h`

控制台输出在调用线程同步打印。文件输出进入队列，由后台线程写入。队列写空时立即刷新 stdio 缓冲区；持续有日志时按 `flush_interval_ms` 攒一批再刷新。`comm_log_flush()` 等待此前已接受的文件日志处理完成，并执行 `fflush` 和 `fsync`（Windows 下为 `_commit`）；普通日志仍是异步写入，未 flush 的记录可能在进程崩溃时丢失。清理在初始化、跨天和定期触发时执行，过期天数与旧分片均参与容量清理；当前活动文件不会被删除，单条超大日志不拆分，因此活动文件可能暂时超过总容量。配置 `cleanup_interval_ms` 控制定期清理间隔，0 表示关闭。

## 示例

初始化：

```c
#include <string.h>
#include "comm_log.h"

CommLogConfig cfg;
memset(&cfg, 0, sizeof(cfg));
cfg.log_dir = "/home/log";
cfg.max_total_bytes = 100ULL * 1024ULL * 1024ULL;
cfg.keep_days = 30;
cfg.queue_capacity = 4096;
cfg.flush_interval_ms = 1000;
cfg.cleanup_interval_ms = 60000;
cfg.level = LOG_LEVEL_INFO;
cfg.console_level = LOG_LEVEL_INFO;
cfg.file_level = LOG_LEVEL_INFO;
comm_log_init(&cfg);
```

业务调用：

```c
LOG_INFO("session start");
LOG_WARN("buffer low");
LOG_ERROR("connect failed");
```

`LOG_FATAL` 用于不可恢复错误：附加当前线程调用栈、写下最后一条日志并终止进程。普通错误用 `LOG_ERROR` / `LOG_WARN`。

```c
LOG_FATAL("fatal error: %d", err);
```

主动栈回溯与崩溃捕获控制：

```c
LOG_BACKTRACE("watchdog-timeout");

// 如业务方或测试框架自行接管崩溃信号，可关闭内置崩溃捕获：
comm_log_set_crash_handler_enabled(0);
```

## 结构

- API：`comm_log_init` / `comm_log_write` / `comm_log_fatal` / `comm_log_dump_backtrace` / `comm_log_set_crash_handler_enabled`
- 门面 `LoggerFacade`：初始化、后台线程、清理、崩溃处理器生命周期管理
- `AsyncDispatcher`：阻塞队列
- `FileSink`：按日期写文件
- `RetentionPolicy` / `TextFormatter`：清理和格式化
- `CrashHandler` / `StackUnwinder` / `SymbolResolver`：跨平台栈回溯、模块符号解析与崩溃捕获
