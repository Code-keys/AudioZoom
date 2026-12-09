/*
 * main.c — FreeRTOS ADB ARM 设备 Demo
 *
 * 演示 FreeRTOS 核心机制 (运行在 Android ARM64 Linux 用户空间):
 *   1. 多任务创建与抢占式调度 (3 个不同优先级任务)
 *   2. 队列通信 (Producer → Consumer)
 *   3. 互斥锁保护共享资源 (stdout 输出)
 *   4. Tick 计数与延时
 *
 * 运行方式:
 *   make && adb push build/freertos_demo /data/local/tmp/ && adb shell /data/local/tmp/freertos_demo
 *   或
 *   ./adb_run.sh
 */

#include "OS/FreeRTOS/KERNEL/include/FreeRTOS.h"
#include "OS/FreeRTOS/KERNEL/include/task.h"
#include "OS/FreeRTOS/KERNEL/include/queue.h"
#include "OS/FreeRTOS/KERNEL/include/semphr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

/* ========================================================================
 *  全局句柄
 * ======================================================================== */

static TaskHandle_t xProducerTaskHandle = NULL;
static TaskHandle_t xConsumerTaskHandle = NULL;
static TaskHandle_t xBlinkTaskHandle    = NULL;
static QueueHandle_t xDataQueue         = NULL;
static SemaphoreHandle_t xPrintMutex    = NULL;

/* ========================================================================
 *  线程安全的打印函数
 * ======================================================================== */

static void safe_print(const char *msg)
{
    xSemaphoreTake(xPrintMutex, portMAX_DELAY);
    printf("%s", msg);
    fflush(stdout);
    xSemaphoreGive(xPrintMutex);
}

/* ========================================================================
 *  任务 1: Producer (优先级 2)
 *
 *  每 500ms 生成一个递增的计数值，通过队列发送给 Consumer。
 *  演示: vTaskDelayUntil() 固定周期延时 + xQueueSend()
 * ======================================================================== */

static void vProducerTask(void *pvParams)
{
    (void)pvParams;
    uint32_t count = 0;
    TickType_t xLastWakeTime;

    /* 获取当前 tick 作为基准 */
    xLastWakeTime = xTaskGetTickCount();

    safe_print("[Producer] Started\n");

    for (;;) {
        count++;

        /* 通过队列发送数据 */
        if (xQueueSend(xDataQueue, &count, pdMS_TO_TICKS(100)) != pdPASS) {
            safe_print("[Producer] Queue FULL!\n");
        }

        /* 固定 500ms 周期延时 (精确) */
        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(500));
    }
}

/* ========================================================================
 *  任务 2: Consumer (优先级 2)
 *
 *  等待队列数据，接收到后输出处理结果。
 *  演示: xQueueReceive() 阻塞等待 + 超时机制
 * ======================================================================== */

static void vConsumerTask(void *pvParams)
{
    (void)pvParams;
    uint32_t received;

    safe_print("[Consumer] Started\n");

    for (;;) {
        /* 阻塞等待队列数据，超时 2 秒 */
        if (xQueueReceive(xDataQueue, &received, pdMS_TO_TICKS(2000)) == pdPASS) {
            /* 正常接收 */
            xSemaphoreTake(xPrintMutex, portMAX_DELAY);
            printf("[Consumer] got: %u\n", (unsigned)received);
            fflush(stdout);
            xSemaphoreGive(xPrintMutex);
        } else {
            /* 超时 — 没有收到数据 */
            safe_print("[Consumer] Timeout - no data\n");
        }
    }
}

/* ========================================================================
 *  任务 3: LED Blink (优先级 3, 最高)
 *
 *  每 250ms 切换一次 "LED" 状态。
 *  演示: 高优先级任务抢占低优先级任务
 * ======================================================================== */

static void vBlinkTask(void *pvParams)
{
    (void)pvParams;
    uint32_t led_state = 0;
    TickType_t xLastWakeTime;

    xLastWakeTime = xTaskGetTickCount();

    safe_print("[Blink] Started\n");

    for (;;) {
        led_state ^= 1;

        xSemaphoreTake(xPrintMutex, portMAX_DELAY);
        printf("[Blink] LED %s\n", led_state ? "ON" : "OFF");
        fflush(stdout);
        xSemaphoreGive(xPrintMutex);

        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(250));
    }
}

/* ========================================================================
 *  信号处理 — Ctrl+C 优雅退出
 * ======================================================================== */

static volatile int g_running = 1;

static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
    printf("\n[Main] Caught signal %d, stopping scheduler...\n", sig);
    fflush(stdout);
    vTaskEndScheduler();
}

/* ========================================================================
 *  应用入口
 * ======================================================================== */
extern
int main_blink(void)
{
    /* 注册信号处理 */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);

    printf("\n");
    printf("============================================\n");
    printf("  FreeRTOS v10.5.1 ADB ARM Demo\n");
    printf("  Target: AArch64 Linux (POSIX Simulator)\n");
    printf("  Device: Android ARM64 via ADB\n");
    printf("============================================\n");
    printf("\n");
    fflush(stdout);

    /* 创建队列 — 深度 5，每个元素 4 字节 (uint32_t) */
    xDataQueue = xQueueCreate(5, sizeof(uint32_t));
    if (xDataQueue == NULL) {
        printf("ERROR: Failed to create queue!\n");
        return 1;
    }

    /* 创建互斥锁 — 保护 stdout 输出 */
    xPrintMutex = xSemaphoreCreateMutex();
    if (xPrintMutex == NULL) {
        printf("ERROR: Failed to create mutex!\n");
        return 1;
    }

    printf("[Main] Creating tasks...\n");
    fflush(stdout);

    /* 创建 Producer 任务 (优先级 2) */
    xTaskCreate(
        vProducerTask,          /* 任务函数 */
        "Producer",             /* 任务名 */
        configMINIMAL_STACK_SIZE, /* 栈大小 */
        NULL,                   /* 参数 */
        2,                      /* 优先级 */
        &xProducerTaskHandle    /* 任务句柄 */
    );

    /* 创建 Consumer 任务 (优先级 2) */
    xTaskCreate(
        vConsumerTask,
        "Consumer",
        configMINIMAL_STACK_SIZE,
        NULL,
        2,
        &xConsumerTaskHandle
    );

    /* 创建 LED Blink 任务 (优先级 3, 最高 — 会抢占其他任务) */
    xTaskCreate(
        vBlinkTask,
        "Blink",
        configMINIMAL_STACK_SIZE,
        NULL,
        3,
        &xBlinkTaskHandle
    );

    printf("[Main] Starting scheduler... (Ctrl+C to stop)\n\n");
    fflush(stdout);

    /*
     * 启动调度器 — 此函数永不返回!
     * 内部会:
     *   1. 创建空闲任务 (优先级 0)
     *   2. 配置 SIGALRM 定时器
     *   3. 启动第一个任务的 pthread
     */
    vTaskStartScheduler();

    /* 不应到达这里 */
    printf("[Main] Scheduler stopped.\n");
    fflush(stdout);

    return 0;
}

/* ========================================================================
 *  FreeRTOS 钩子函数
 * ======================================================================== */

/*
 * Idle 钩子 — 空闲任务每 tick 调用一次
 */
void vApplicationIdleHook(void)
{
    /* POSIX 模拟器: 让出 CPU 给其他 pthread */
    /* sched_yield() 已在 port.c 中处理 */
}

/*
 * 栈溢出钩子 — configCHECK_FOR_STACK_OVERFLOW == 2 时触发
 * (POSIX 移植层不支持此功能，保留代码以供参考)
 */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    printf("\n*** STACK OVERFLOW in task: %s ***\n", pcTaskName);
    fflush(stdout);
    for (;;) {}
}
