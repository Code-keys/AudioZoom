/*
 * FreeRTOSConfig.h — ADB ARM 设备 (AArch64 Linux) POSIX 模拟器配置
 *
 * 基于 QEMU_lm3s6965 FreeRTOSConfig.h 适配:
 *   - 移除 Cortex-M3 硬件相关配置 (NVIC, SysTick 等)
 *   - 适配 POSIX 移植层 (pthread, SIGALRM)
 *   - 使用 libc printf 替代 semihosting UART
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* ========================================================================
 *  时钟配置 — POSIX 模拟器使用 ITIMER_REAL + SIGALRM
 * ======================================================================== */

/* 时钟频率 (POSIX 模拟器不直接使用，但 FreeRTOS 内部需要) */
#define configCPU_CLOCK_HZ                  (600000000UL)

/* SysTick 频率 (1ms tick — 通过 SIGALRM 实现) */
#define configTICK_RATE_HZ                  (1000)

/* ========================================================================
 *  调度器配置
 * ======================================================================== */

#define configUSE_PREEMPTION               1   /* 抢占式调度 */
#define configUSE_TIME_SLICING             1   /* 同优先级时间片轮转 */
#define configMAX_PRIORITIES               5   /* 优先级数量 (0~4) */

/* 最小栈大小 — POSIX 移植层需要较大栈 (Android PTHREAD_STACK_MIN = 16KB) */
#define configMINIMAL_STACK_SIZE           (32 * 1024 / sizeof(StackType_t))
#define configMAX_TASK_NAME_LEN            16  /* 任务名最大长度 */
#define configUSE_16_BIT_TICKS             0   /* 使用 32-bit tick */
#define configIDLE_SHOULD_YIELD            1   /* 空闲任务让出给同优先级任务 */
#define configUSE_TASK_NOTIFICATIONS       1   /* 任务通知机制 */

/* ========================================================================
 *  内存配置 — POSIX 移植层不支持静态分配
 * ======================================================================== */

#define configSUPPORT_STATIC_ALLOCATION    0   /* POSIX 移植层不支持 */
#define configSUPPORT_DYNAMIC_ALLOCATION   1   /* 使用动态分配 (libc malloc) */
#define configTOTAL_HEAP_SIZE              (512 * 1024) /* 512KB 堆 */

/* ========================================================================
 *  钩子函数
 * ======================================================================== */

#define configUSE_IDLE_HOOK                0
#define configUSE_TICK_HOOK                0
#define configCHECK_FOR_STACK_OVERFLOW     0   /* POSIX 移植层不支持 */

/* ========================================================================
 *  运行时统计
 * ======================================================================== */

#define configGENERATE_RUN_TIME_STATS      0
#define configUSE_TRACE_FACILITY           1   /* 启用追踪 (uxTaskGetSystemState) */
#define configUSE_STATS_FORMATTING_FUNCTIONS 0

/* ========================================================================
 *  软件定时器 — POSIX 移植层需要 Timer Task
 * ======================================================================== */

#define configUSE_TIMERS                   1
#define configTIMER_TASK_PRIORITY          3
#define configTIMER_QUEUE_LENGTH           10
#define configTIMER_TASK_STACK_DEPTH       configMINIMAL_STACK_SIZE

/* ========================================================================
 *  互斥锁 / 递归互斥锁
 * ======================================================================== */

#define configUSE_MUTEXES                  1
#define configUSE_RECURSIVE_MUTEXES        0
#define configUSE_COUNTING_SEMAPHORES      0

/* ========================================================================
 *  可选 API 裁剪
 * ======================================================================== */

#define INCLUDE_vTaskPrioritySet           1
#define INCLUDE_uxTaskPriorityGet          1
#define INCLUDE_vTaskDelete                1
#define INCLUDE_vTaskCleanUpResources      0
#define INCLUDE_vTaskSuspend               1
#define INCLUDE_vTaskDelayUntil            1
#define INCLUDE_vTaskDelay                 1
#define INCLUDE_xTaskGetSchedulerState     1
#define INCLUDE_xTaskGetCurrentTaskHandle  1
#define INCLUDE_xTaskGetIdleTaskHandle     1   /* POSIX 移植层需要 */
#define INCLUDE_uxTaskGetStackHighWaterMark 0

/* ========================================================================
 *  FreeRTOS 断言 — 调试时可启用
 * ======================================================================== */

#include <stdio.h>

#define configASSERT(x)  do { if(!(x)) { \
    fprintf(stderr, "WARN: configASSERT failed: %s:%d\n", __FILE__, __LINE__); \
}} while(0)

#endif /* FREERTOS_CONFIG_H */
