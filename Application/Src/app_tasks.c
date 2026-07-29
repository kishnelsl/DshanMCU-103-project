#include "app_tasks.h"

#include "app_config.h"

TaskHandle_t g_controlTaskHandle = NULL;   /* 控制任务句柄。 */
TaskHandle_t g_inputTaskHandle = NULL;     /* 输入任务句柄。 */
TaskHandle_t g_sensorTaskHandle = NULL;    /* 传感器任务句柄。 */
TaskHandle_t g_sharedIoTaskHandle = NULL;  /* 共享IO任务句柄。 */
TaskHandle_t g_displayTaskHandle = NULL;   /* 显示任务句柄。 */
TaskHandle_t g_indicatorTaskHandle = NULL; /* 指示灯任务句柄。 */

/**
 * @brief 按照预设栈空间和优先级创建六个应用任务。
 * @return 六个任务全部创建成功返回APP_STATUS_OK，内存不足返回APP_STATUS_NO_MEMORY。
 */
AppStatus_t AppTasks_Create(void)
{
    /* 创建唯一负责修改系统状态的控制任务。 */
    if (xTaskCreate(AppControlTask,
                    "Control",
                    APP_CONTROL_TASK_STACK_DEPTH,
                    NULL,
                    APP_CONTROL_TASK_PRIORITY,
                    &g_controlTaskHandle) != pdPASS)
    {
        return APP_STATUS_NO_MEMORY;
    }

    /* 创建负责K1、EC11和红外遥控器的输入任务。 */
    if (xTaskCreate(AppInputTask,
                    "Input",
                    APP_INPUT_TASK_STACK_DEPTH,
                    NULL,
                    APP_INPUT_TASK_PRIORITY,
                    &g_inputTaskHandle) != pdPASS)
    {
        return APP_STATUS_NO_MEMORY;
    }

    /* 创建负责DHT11、光敏电阻和MPU6050的传感器任务。 */
    if (xTaskCreate(AppSensorTask,
                    "Sensor",
                    APP_SENSOR_TASK_STACK_DEPTH,
                    NULL,
                    APP_SENSOR_TASK_PRIORITY,
                    &g_sensorTaskHandle) != pdPASS)
    {
        return APP_STATUS_NO_MEMORY;
    }

    /* 创建负责HC-SR04和W25Q64串行访问的共享IO任务。 */
    if (xTaskCreate(AppSharedIoTask,
                    "SharedIo",
                    APP_SHARED_IO_TASK_STACK_DEPTH,
                    NULL,
                    APP_SHARED_IO_TASK_PRIORITY,
                    &g_sharedIoTaskHandle) != pdPASS)
    {
        return APP_STATUS_NO_MEMORY;
    }

    /* 创建唯一负责操作OLED的显示任务。 */
    if (xTaskCreate(AppDisplayTask,
                    "Display",
                    APP_DISPLAY_TASK_STACK_DEPTH,
                    NULL,
                    APP_DISPLAY_TASK_PRIORITY,
                    &g_displayTaskHandle) != pdPASS)
    {
        return APP_STATUS_NO_MEMORY;
    }

    /* 创建唯一负责操作RGB灯和板载LED的指示灯任务。 */
    if (xTaskCreate(AppIndicatorTask,
                    "Indicator",
                    APP_INDICATOR_TASK_STACK_DEPTH,
                    NULL,
                    APP_INDICATOR_TASK_PRIORITY,
                    &g_indicatorTaskHandle) != pdPASS)
    {
        return APP_STATUS_NO_MEMORY;
    }

    return APP_STATUS_OK;
}
