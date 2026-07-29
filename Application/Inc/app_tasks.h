#ifndef APP_TASKS_H
#define APP_TASKS_H

#include "FreeRTOS.h"
#include "task.h"

#include "app_types.h"

#ifdef __cplusplus
extern "C" {
#endif

extern TaskHandle_t g_controlTaskHandle;   /* 控制任务句柄。 */
extern TaskHandle_t g_inputTaskHandle;     /* 输入任务句柄。 */
extern TaskHandle_t g_sensorTaskHandle;    /* 传感器任务句柄。 */
extern TaskHandle_t g_sharedIoTaskHandle;  /* 共享IO任务句柄。 */
extern TaskHandle_t g_displayTaskHandle;   /* 显示任务句柄。 */
extern TaskHandle_t g_indicatorTaskHandle; /* 指示灯任务句柄。 */

/**
 * @brief 创建控制、输入、传感器、共享IO、显示和指示灯任务。
 * @return 全部创建成功返回APP_STATUS_OK，内存不足返回APP_STATUS_NO_MEMORY。
 */
AppStatus_t AppTasks_Create(void);

/**
 * @brief 控制任务入口，集中处理事件并维护系统唯一状态。
 * @param argument FreeRTOS任务参数，当前未使用。
 */
void AppControlTask(void *argument);

/**
 * @brief 输入任务入口，负责K1、EC11和红外遥控输入。
 * @param argument FreeRTOS任务参数，当前未使用。
 */
void AppInputTask(void *argument);

/**
 * @brief 传感器任务入口，负责DHT11、光敏电阻和MPU6050采样。
 * @param argument FreeRTOS任务参数，当前未使用。
 */
void AppSensorTask(void *argument);

/**
 * @brief 共享IO任务入口，串行操作HC-SR04和W25Q64。
 * @param argument FreeRTOS任务参数，当前未使用。
 */
void AppSharedIoTask(void *argument);

/**
 * @brief 显示任务入口，独占OLED显示接口。
 * @param argument FreeRTOS任务参数，当前未使用。
 */
void AppDisplayTask(void *argument);

/**
 * @brief 指示灯任务入口，独占RGB灯和板载LED接口。
 * @param argument FreeRTOS任务参数，当前未使用。
 */
void AppIndicatorTask(void *argument);

#ifdef __cplusplus
}
#endif

#endif /* APP_TASKS_H */
