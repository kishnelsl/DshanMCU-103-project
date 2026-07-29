#include "app_fault.h"

#include "FreeRTOS.h"
#include "task.h"
#include "stm32f1xx_hal.h"

volatile uint32_t g_appFaultCode = APP_FAULT_NONE; /* 最近一次致命故障的分类编号。 */
volatile uint32_t g_appFaultCfsr = 0U;             /* 可配置故障状态寄存器快照。 */
volatile uint32_t g_appFaultHfsr = 0U;             /* 硬故障状态寄存器快照。 */
volatile uint32_t g_appFaultBfar = 0U;             /* 总线故障地址寄存器快照。 */
volatile uint32_t g_appFaultMmfar = 0U;            /* 存储管理故障地址寄存器快照。 */
volatile char g_appFaultTaskName[configMAX_TASK_NAME_LEN] = {0}; /* 栈溢出任务名称。 */

/**
 * @brief 把任务名称复制到掉电前可由调试器读取的全局缓冲区。
 * @param task_name 待复制的任务名称，空指针表示没有任务名称。
 */
static void AppFault_CopyTaskName(const char *task_name)
{
    uint32_t name_index; /* 当前复制或清空的任务名称字符索引。 */

    for (name_index = 0U; name_index < configMAX_TASK_NAME_LEN; name_index++)
    {
        g_appFaultTaskName[name_index] = '\0';
    }

    if (task_name == NULL)
    {
        return;
    }

    for (name_index = 0U;
         (name_index + 1U < configMAX_TASK_NAME_LEN) && (task_name[name_index] != '\0');
         name_index++)
    {
        g_appFaultTaskName[name_index] = task_name[name_index];
    }
}

/**
 * @brief 记录故障寄存器和可选任务名称，然后关闭中断并停机。
 * @param code 本次致命故障的分类编号。
 * @param task_name 可选的任务名称，非任务故障传入空指针。
 */
void AppFault_Halt(AppFaultCode_t code, const char *task_name)
{
    __disable_irq();
    g_appFaultCode = (uint32_t)code;
    g_appFaultCfsr = SCB->CFSR;
    g_appFaultHfsr = SCB->HFSR;
    g_appFaultBfar = SCB->BFAR;
    g_appFaultMmfar = SCB->MMFAR;
    AppFault_CopyTaskName(task_name);

    for (;;)
    {
        __NOP();
    }
}

/**
 * @brief configASSERT失败时记录断言故障并停机。
 */
void AppFault_AssertFailed(void)
{
    AppFault_Halt(APP_FAULT_ASSERT, NULL);
}

/**
 * @brief FreeRTOS动态堆分配失败时记录故障并停机。
 */
void vApplicationMallocFailedHook(void)
{
    AppFault_Halt(APP_FAULT_MALLOC, NULL);
}

/**
 * @brief FreeRTOS检测到任务栈溢出时记录任务名称并停机。
 * @param task_handle 发生栈溢出的任务句柄。
 * @param task_name 发生栈溢出的任务名称。
 */
void vApplicationStackOverflowHook(TaskHandle_t task_handle, char *task_name)
{
    (void)task_handle;
    AppFault_Halt(APP_FAULT_STACK_OVERFLOW, task_name);
}
