/*
 * android_compat.h — Android Bionic 兼容性补丁
 *
 * Android Bionic libc 不支持 pthread_cancel()。
 * 本头文件提供替代实现:
 *   - pthread_cancel(): 发送 SIGUSR2 使目标线程退出
 *   - pthread_setcancelstate(): 空操作 (Android 不支持取消)
 *
 * 使用方式: 在编译参数中 -include android_compat.h
 */

#ifndef ANDROID_COMPAT_H
#define ANDROID_COMPAT_H

#ifdef __ANDROID__

#include <pthread.h>
#include <signal.h>
#include <errno.h>

/*
 * Android Bionic pthread_cancel 替代实现
 *
 * pthread_cancel 的标准行为是异步取消线程。
 * Android 不支持此功能，我们通过发送 SIGUSR2 信号来模拟。
 * 线程在收到信号后会通过 pthread_exit() 退出。
 *
 * 注意: 这不是完整的 pthread_cancel 实现，
 * 但足以满足 FreeRTOS POSIX 移植层的需求。
 */

/* 用于线程取消的信号处理器 */
static void __android_cancel_handler(int sig)
{
    (void)sig;
    pthread_exit(NULL);
}

/* 替代 pthread_cancel */
static inline int __android_pthread_cancel(pthread_t thread)
{
    static int handler_installed = 0;

    /* 安装信号处理器 (仅一次) */
    if (!handler_installed) {
        struct sigaction sa;
        sa.sa_flags = 0;
        sa.sa_handler = __android_cancel_handler;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGUSR2, &sa, NULL);
        handler_installed = 1;
    }

    return pthread_kill(thread, SIGUSR2);
}

/* 用我们的实现替代 pthread_cancel */
#define pthread_cancel(t) __android_pthread_cancel(t)

/* Android Bionic 不支持 pthread_setcancelstate，提供空实现 */
#define pthread_setcancelstate(state, oldstate) (0)

#endif /* __ANDROID__ */

#endif /* ANDROID_COMPAT_H */
