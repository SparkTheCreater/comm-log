#ifndef COMM_THREAD_H
#define COMM_THREAD_H

#include "comm_types.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <process.h>
#include <new>

typedef HANDLE COMM_THREAD_HANDLE;
#define COMM_INVALID_THREAD ((COMM_THREAD_HANDLE)(NULL))
#else
#include <pthread.h>
#include <sched.h>

typedef pthread_t COMM_THREAD_HANDLE;
#define COMM_INVALID_THREAD ((COMM_THREAD_HANDLE)(-1))
#endif

typedef void* (CALLBACK *COMM_THREAD_START_ROUTINE)(void*);

class Thread
{
public:
    static COMM_THREAD_HANDLE Create(COMM_THREAD_START_ROUTINE StartAddress,
                                     void* Params,
                                     uint32 StackSize = 0,
                                     bool IsSuspend = false,
                                     int32 Priority = 0,
                                     int32 SchedPolicy = 0)
    {
#if defined(_WIN32)
        (void)SchedPolicy;
        if (StartAddress == NULL)
        {
            return COMM_INVALID_THREAD;
        }
        StartContext* context = new (std::nothrow) StartContext();
        if (context == NULL)
        {
            return COMM_INVALID_THREAD;
        }
        context->start = StartAddress;
        context->params = Params;

        uintptr_t raw = _beginthreadex(NULL,
                                       StackSize,
                                       &Thread::WinTrampoline,
                                       context,
                                       IsSuspend ? CREATE_SUSPENDED : 0U,
                                       NULL);
        if (raw == 0)
        {
            delete context;
            return COMM_INVALID_THREAD;
        }
        COMM_THREAD_HANDLE handle = reinterpret_cast<COMM_THREAD_HANDLE>(raw);
        if (Priority != 0)
        {
            ::SetThreadPriority(handle, Priority);
        }
        return handle;
#else
        (void)IsSuspend;

        pthread_attr_t attr;
        pthread_attr_init(&attr);

        if (StackSize > 0)
        {
            pthread_attr_setstacksize(&attr, StackSize);
        }

        if (SchedPolicy != 0)
        {
            pthread_attr_setschedpolicy(&attr, SchedPolicy);
        }

        if (Priority != 0)
        {
            struct sched_param param;
            param.sched_priority = Priority;
            pthread_attr_setschedparam(&attr, &param);
        }

        COMM_THREAD_HANDLE handle;
        int ret = pthread_create(&handle, &attr, StartAddress, Params);
        pthread_attr_destroy(&attr);

        if (ret != 0)
        {
            return COMM_INVALID_THREAD;
        }
        return handle;
#endif
    }

    static int32 Wait(COMM_THREAD_HANDLE ThreadHandle)
    {
#if defined(_WIN32)
        if (ThreadHandle == COMM_INVALID_THREAD || ThreadHandle == INVALID_HANDLE_VALUE)
        {
            return RET_ERROR;
        }
        if (::GetThreadId(ThreadHandle) == ::GetCurrentThreadId())
        {
            return RET_ERROR;
        }
        if (::WaitForSingleObject(ThreadHandle, INFINITE) != WAIT_OBJECT_0)
        {
            return RET_ERROR;
        }
        return ::CloseHandle(ThreadHandle) ? RET_OK : RET_ERROR;
#else
        if (pthread_join(ThreadHandle, NULL) == 0)
        {
            return RET_OK;
        }
        return RET_ERROR;
#endif
    }

private:
#if defined(_WIN32)
    struct StartContext
    {
        COMM_THREAD_START_ROUTINE start;
        void* params;
    };

    static unsigned __stdcall WinTrampoline(void* data)
    {
        StartContext* context = static_cast<StartContext*>(data);
        COMM_THREAD_START_ROUTINE start = context->start;
        void* params = context->params;
        delete context;
        start(params);
        return 0;
    }
#endif
};

#endif
