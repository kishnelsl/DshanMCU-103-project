#ifndef APP_FAULT_H
#define APP_FAULT_H

#include <stdint.h>

/* 可由调试器读取的应用停机原因编号。 */
typedef enum
{
    APP_FAULT_NONE = 0,          /* 尚未记录故障。 */
    APP_FAULT_ASSERT = 1,        /* configASSERT条件失败。 */
    APP_FAULT_MALLOC = 2,        /* FreeRTOS动态堆分配失败。 */
    APP_FAULT_STACK_OVERFLOW = 3,/* FreeRTOS检测到任务栈溢出。 */
    APP_FAULT_HARD = 4,          /* Cortex-M3进入HardFault。 */
    APP_FAULT_MEMORY = 5,        /* Cortex-M3进入MemManage Fault。 */
    APP_FAULT_BUS = 6,           /* Cortex-M3进入BusFault。 */
    APP_FAULT_USAGE = 7          /* Cortex-M3进入UsageFault。 */
} AppFaultCode_t;

extern volatile uint32_t g_appFaultCode;       /* 最近一次致命故障的AppFaultCode_t编号。 */
extern volatile uint32_t g_appFaultCfsr;       /* Cortex-M3可配置故障状态寄存器快照。 */
extern volatile uint32_t g_appFaultHfsr;       /* Cortex-M3硬故障状态寄存器快照。 */
extern volatile uint32_t g_appFaultBfar;       /* Cortex-M3总线故障地址寄存器快照。 */
extern volatile uint32_t g_appFaultMmfar;      /* Cortex-M3存储管理故障地址寄存器快照。 */
extern volatile char g_appFaultTaskName[];     /* 栈溢出任务名称；其他故障保持为空字符串。 */

/**
 * @brief 记录故障寄存器和可选任务名称，然后关闭中断并停机。
 * @param code 本次致命故障的分类编号。
 * @param task_name 可选的任务名称，非任务故障传入空指针。
 */
void AppFault_Halt(AppFaultCode_t code, const char *task_name);

/**
 * @brief configASSERT失败时使用的无参数停机入口。
 */
void AppFault_AssertFailed(void);

#endif /* APP_FAULT_H */
