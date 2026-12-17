#include "comm_log.h"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <direct.h>
#else
#include <dirent.h>
#include <unistd.h>
#if defined(__linux__) || defined(__APPLE__)
#include <csignal>
#include <sys/stat.h>
#include <sys/wait.h>
#endif
#endif

#if defined(__SANITIZE_ADDRESS__)
#define COMM_TEST_HAS_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define COMM_TEST_HAS_ASAN 1
#endif
#endif

#if defined(__SANITIZE_THREAD__)
#define COMM_TEST_HAS_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define COMM_TEST_HAS_TSAN 1
#endif
#endif

static int g_failed = 0;

#define CHECK(cond)                                                          \
    do                                                                       \
    {                                                                        \
        if (!(cond))                                                         \
        {                                                                    \
            fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);   \
            g_failed++;                                                      \
        }                                                                    \
    } while (0)

#define REQUIRE(cond)                                                        \
    do                                                                       \
    {                                                                        \
        if (!(cond))                                                         \
        {                                                                    \
            fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);   \
            g_failed++;                                                      \
            return;                                                          \
        }                                                                    \
    } while (0)

void CommLogTestTriggerBacktraceSample(volatile int* sink);

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#elif defined(_MSC_VER)
__declspec(noinline)
#endif
void CommLogTestTriggerBacktraceSample(volatile int* sink)
{
    LOG_BACKTRACE("compat-bt-tag");
    // Prevent sibling-call optimization so CommLogTestTriggerBacktraceSample keeps its stack frame in Release (-O2).
    *sink = *sink + 1;
}

namespace
{
std::string CreateTempLogDir(const char* prefix)
{
#if defined(_WIN32)
    static std::atomic<unsigned> seq(0);
    char temp_base[MAX_PATH];
    DWORD len = GetTempPathA(MAX_PATH, temp_base);
    if (len == 0 || len >= MAX_PATH)
    {
        return std::string();
    }
    char dir[MAX_PATH];
    snprintf(dir, sizeof(dir), "%s%s-%lu-%u",
             temp_base,
             prefix,
             static_cast<unsigned long>(GetCurrentProcessId()),
             seq.fetch_add(1));
    if (_mkdir(dir) != 0)
    {
        return std::string();
    }
    return std::string(dir);
#else
    std::string pattern = std::string("/tmp/") + prefix + "-XXXXXX";
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", pattern.c_str());
    if (mkdtemp(buf) == nullptr)
    {
        return std::string();
    }
    return std::string(buf);
#endif
}

std::string ReadFileText(const std::string& path)
{
    std::ifstream input(path.c_str(), std::ios::binary);
    if (!input.is_open())
    {
        return std::string();
    }
    return std::string(std::istreambuf_iterator<char>(input),
                       std::istreambuf_iterator<char>());
}

void ReadAndRemoveLogs(const std::string& directory,
                       std::string& contents,
                       unsigned& log_count,
                       std::string* crash_contents = nullptr,
                       bool* has_crash_log = nullptr)
{
    if (has_crash_log != nullptr)
    {
        *has_crash_log = false;
    }
#if defined(_WIN32)
    WIN32_FIND_DATAA fd;
    const std::string pattern = directory + "\\*";
    HANDLE handle = FindFirstFileA(pattern.c_str(), &fd);
    CHECK(handle != INVALID_HANDLE_VALUE);
    if (handle != INVALID_HANDLE_VALUE)
    {
        do
        {
            const std::string name(fd.cFileName);
            if (name == "." || name == "..")
            {
                continue;
            }
            const std::string path = directory + "\\" + name;
            if (name == "crash.log")
            {
                if (has_crash_log != nullptr)
                {
                    *has_crash_log = true;
                }
                if (crash_contents != nullptr)
                {
                    *crash_contents = ReadFileText(path);
                }
            }
            else if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".log") == 0)
            {
                ++log_count;
                std::ifstream input(path.c_str(), std::ios::binary);
                CHECK(input.is_open());
                if (input.is_open())
                {
                    contents.append(std::istreambuf_iterator<char>(input),
                                    std::istreambuf_iterator<char>());
                }
            }
            CHECK(DeleteFileA(path.c_str()) != 0);
        }
        while (FindNextFileA(handle, &fd) != 0);
        FindClose(handle);
    }
    CHECK(_rmdir(directory.c_str()) == 0);
#else
    DIR* entries = opendir(directory.c_str());
    if (entries != nullptr)
    {
        for (;;)
        {
            errno = 0;
            const dirent* entry = readdir(entries);
            if (entry == nullptr)
            {
                CHECK(errno == 0);
                break;
            }
            const std::string name(entry->d_name);
            if (name == "." || name == "..")
            {
                continue;
            }
            const std::string path = directory + "/" + name;
            if (name == "crash.log")
            {
                if (has_crash_log != nullptr)
                {
                    *has_crash_log = true;
                }
                if (crash_contents != nullptr)
                {
                    *crash_contents = ReadFileText(path);
                }
            }
            else if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".log") == 0)
            {
                ++log_count;
                std::ifstream input(path.c_str(), std::ios::binary);
                CHECK(input.is_open());
                if (input.is_open())
                {
                    contents.append(std::istreambuf_iterator<char>(input),
                                    std::istreambuf_iterator<char>());
                }
            }
            CHECK(unlink(path.c_str()) == 0);
        }
        CHECK(closedir(entries) == 0);
    }
    else
    {
        CHECK(entries != nullptr);
    }
    CHECK(rmdir(directory.c_str()) == 0);
#endif
}

void TestLegacyLogMacrosWriteToDisk()
{
    const std::string directory = CreateTempLogDir("comm-log");
    REQUIRE(!directory.empty());

    CommLogConfig config = {};
    config.log_dir = directory.c_str();
    config.queue_capacity = 32;
    config.flush_interval_ms = 25;
    config.console_level = LOG_LEVEL_NONE;
    config.file_level = LOG_LEVEL_INFO;
    config.level = LOG_LEVEL_INFO;
    const int32 init_result = comm_log_init(&config);
    CHECK(init_result == RET_OK);
    if (init_result == RET_OK)
    {
        LOG_INFO("wave-one compatibility %s", "info");
        LOG_WARN("wave-one compatibility %s", "warning");
        LOG_ERROR("wave-one compatibility %s", "error");
        comm_log_flush();
        CHECK(comm_log_get_last_io_error() == 0);
        comm_log_fini();
        CHECK(comm_log_get_last_io_error() == 0);
    }

    std::string contents;
    unsigned log_count = 0;
    bool has_crash_log = false;
    ReadAndRemoveLogs(directory, contents, log_count, nullptr, &has_crash_log);
    CHECK(log_count == 1U);
    CHECK(!has_crash_log);
    CHECK(contents.find("wave-one compatibility info") != std::string::npos);
    CHECK(contents.find("wave-one compatibility warning") != std::string::npos);
    CHECK(contents.find("wave-one compatibility error") != std::string::npos);
}

void TestBacktraceMacroCapturesCallerFrames()
{
    // Uninitialized calls must safely fall back to stderr without crashing.
    comm_log_dump_backtrace("comm_log_crash_test.cpp", "uninit", 0, nullptr);

    const std::string directory = CreateTempLogDir("comm-log-bt");
    REQUIRE(!directory.empty());

    CommLogConfig config = {};
    config.log_dir = directory.c_str();
    config.queue_capacity = 32;
    config.flush_interval_ms = 25;
    config.console_level = LOG_LEVEL_NONE;
    config.file_level = LOG_LEVEL_INFO;
    config.level = LOG_LEVEL_INFO;
    REQUIRE(comm_log_init(&config) == RET_OK);

    volatile int sink = 0;
    CommLogTestTriggerBacktraceSample(&sink);
    CHECK(sink == 1);

    comm_log_flush();
    comm_log_fini();

    std::string contents;
    unsigned log_count = 0;
    bool has_crash_log = false;
    ReadAndRemoveLogs(directory, contents, log_count, nullptr, &has_crash_log);
    CHECK(log_count == 1U);
    CHECK(!has_crash_log);
    CHECK(contents.find("Backtrace [compat-bt-tag]") != std::string::npos);
    CHECK(contents.find("(0 frames") == std::string::npos);
    CHECK(contents.find(".nostrip") == std::string::npos);
#if defined(__linux__) || defined(__APPLE__)
    CHECK(contents.find("CommLogTestTriggerBacktraceSample") != std::string::npos);
#endif
#if defined(__linux__)
    CHECK(contents.find("addr2line -f -C -p -e ") != std::string::npos);
#elif defined(__APPLE__)
    CHECK(contents.find("atos -o ") != std::string::npos);
#elif defined(_WIN32)
    CHECK(contents.find("unwinder=win32-capture") != std::string::npos);
#endif
}

void TestConcurrentBacktraceAndReinitIsRaceFree()
{
    const std::string directory = CreateTempLogDir("comm-log-race");
    REQUIRE(!directory.empty());

    CommLogConfig config = {};
    config.log_dir = directory.c_str();
    config.queue_capacity = 64;
    config.flush_interval_ms = 20;
    config.console_level = LOG_LEVEL_NONE;
    config.file_level = LOG_LEVEL_INFO;
    config.level = LOG_LEVEL_INFO;

    std::atomic<bool> stop(false);
    std::thread bt_thread([&stop]()
    {
        while (!stop.load())
        {
            LOG_BACKTRACE("concurrent-bt");
            std::this_thread::yield();
        }
    });

    for (int i = 0; i < 10; ++i)
    {
        comm_log_set_crash_handler_enabled((i % 2) == 0 ? 1 : 0);
        CHECK(comm_log_init(&config) == RET_OK);
        LOG_INFO("reinit-cycle-%d", i);
        comm_log_flush();
        comm_log_fini();
    }

    stop.store(true);
    bt_thread.join();
    comm_log_set_crash_handler_enabled(1);

    std::string contents;
    unsigned log_count = 0;
    bool has_crash_log = false;
    ReadAndRemoveLogs(directory, contents, log_count, nullptr, &has_crash_log);
    CHECK(log_count > 0U);
    CHECK(!has_crash_log);
}

#if (defined(__linux__) || defined(__APPLE__)) && !defined(COMM_TEST_HAS_ASAN) && !defined(COMM_TEST_HAS_TSAN)
void TestFatalLogWritesSingleBacktraceWithoutCrashLog()
{
    const std::string directory = CreateTempLogDir("comm-log-fatal");
    REQUIRE(!directory.empty());
    const std::string stderr_path = directory + "/child_stderr.txt";

    std::fflush(nullptr);
    const pid_t pid = fork();
    REQUIRE(pid >= 0);
    if (pid == 0)
    {
        FILE* redirected = std::freopen(stderr_path.c_str(), "w", stderr);
        if (redirected == nullptr)
        {
            _exit(120);
        }
        CommLogConfig config = {};
        config.log_dir = directory.c_str();
        config.queue_capacity = 32;
        config.flush_interval_ms = 20;
        config.console_level = LOG_LEVEL_NONE;
        config.file_level = LOG_LEVEL_INFO;
        config.level = LOG_LEVEL_INFO;
        if (comm_log_init(&config) != RET_OK)
        {
            _exit(121);
        }
        LOG_FATAL("compat-fatal-%d", 42);
        _exit(122);
    }

    int status = 0;
    REQUIRE(waitpid(pid, &status, 0) == pid);
    CHECK(WIFSIGNALED(status));
    if (WIFSIGNALED(status))
    {
        CHECK(WTERMSIG(status) == SIGABRT);
    }

    const std::string stderr_text = ReadFileText(stderr_path);
    CHECK(stderr_text.find("CRASH BACKTRACE") == std::string::npos);

    std::string contents;
    unsigned log_count = 0;
    bool has_crash_log = false;
    ReadAndRemoveLogs(directory, contents, log_count, nullptr, &has_crash_log);
    CHECK(log_count == 1U);
    CHECK(!has_crash_log);
    CHECK(contents.find("compat-fatal-42") != std::string::npos);
    CHECK(contents.find("Backtrace [LOG_FATAL]") != std::string::npos);
}

void TestCrashHandlerCapturesSigsegvAndRespectsDisable()
{
    {
        const std::string directory = CreateTempLogDir("comm-log-crash-on");
        REQUIRE(!directory.empty());
        const std::string stderr_path = directory + "/child_stderr.txt";

        std::fflush(nullptr);
        const pid_t pid = fork();
        REQUIRE(pid >= 0);
        if (pid == 0)
        {
            FILE* redirected = std::freopen(stderr_path.c_str(), "w", stderr);
            if (redirected == nullptr)
            {
                _exit(120);
            }
            CommLogConfig config = {};
            config.log_dir = directory.c_str();
            config.queue_capacity = 32;
            config.flush_interval_ms = 20;
            config.console_level = LOG_LEVEL_NONE;
            config.file_level = LOG_LEVEL_INFO;
            config.level = LOG_LEVEL_INFO;
            if (comm_log_init(&config) != RET_OK)
            {
                _exit(121);
            }
            raise(SIGSEGV);
            _exit(122);
        }

        int status = 0;
        REQUIRE(waitpid(pid, &status, 0) == pid);
        CHECK(WIFSIGNALED(status));
        if (WIFSIGNALED(status))
        {
            CHECK(WTERMSIG(status) == SIGSEGV);
        }

        std::string contents;
        std::string crash_contents;
        unsigned log_count = 0;
        bool has_crash_log = false;
        ReadAndRemoveLogs(directory, contents, log_count, &crash_contents, &has_crash_log);
        CHECK(has_crash_log);
        CHECK(crash_contents.find("CRASH BACKTRACE") != std::string::npos);
        CHECK(crash_contents.find("SIGSEGV") != std::string::npos);
        CHECK(crash_contents.find("Stack Trace (") != std::string::npos);
        CHECK(crash_contents.find("Offline Resolve:") != std::string::npos);
        CHECK(crash_contents.find(".nostrip") == std::string::npos);
    }

    {
        const std::string directory = CreateTempLogDir("comm-log-crash-off");
        REQUIRE(!directory.empty());

        std::fflush(nullptr);
        const pid_t pid = fork();
        REQUIRE(pid >= 0);
        if (pid == 0)
        {
            comm_log_set_crash_handler_enabled(0);
            CommLogConfig config = {};
            config.log_dir = directory.c_str();
            config.queue_capacity = 32;
            config.flush_interval_ms = 20;
            config.console_level = LOG_LEVEL_NONE;
            config.file_level = LOG_LEVEL_INFO;
            config.level = LOG_LEVEL_INFO;
            if (comm_log_init(&config) != RET_OK)
            {
                _exit(121);
            }
            raise(SIGSEGV);
            _exit(122);
        }

        int status = 0;
        REQUIRE(waitpid(pid, &status, 0) == pid);
        CHECK(WIFSIGNALED(status));
        if (WIFSIGNALED(status))
        {
            CHECK(WTERMSIG(status) == SIGSEGV);
        }

        std::string contents;
        unsigned log_count = 0;
        bool has_crash_log = false;
        ReadAndRemoveLogs(directory, contents, log_count, nullptr, &has_crash_log);
        CHECK(!has_crash_log);
    }
}
#endif
}

int main()
{
    TestLegacyLogMacrosWriteToDisk();
    TestBacktraceMacroCapturesCallerFrames();
    TestConcurrentBacktraceAndReinitIsRaceFree();
#if (defined(__linux__) || defined(__APPLE__)) && !defined(COMM_TEST_HAS_ASAN) && !defined(COMM_TEST_HAS_TSAN)
    TestFatalLogWritesSingleBacktraceWithoutCrashLog();
    TestCrashHandlerCapturesSigsegvAndRespectsDisable();
#endif
    if (g_failed)
    {
        fprintf(stderr, "comm_log_crash_test failed=%d\n", g_failed);
        return 1;
    }
    printf("comm_log_crash_test passed\n");
    return 0;
}
