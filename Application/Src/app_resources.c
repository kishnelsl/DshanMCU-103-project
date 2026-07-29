#include "app_resources.h"

#include "app_config.h"

QueueHandle_t g_appEventQueue = NULL;   /* 各输入任务向控制任务发送事件的队列句柄。 */
QueueHandle_t g_uiQueue = NULL;         /* 控制任务向显示任务发送UI快照的队列句柄。 */
QueueHandle_t g_indicatorQueue = NULL;  /* 控制任务向指示灯任务发送灯效命令的队列句柄。 */
QueueHandle_t g_storageQueue = NULL;    /* 控制任务向共享IO任务发送存储请求的队列句柄。 */

SemaphoreHandle_t g_i2c1Mutex = NULL;   /* OLED与MPU6050共用I2C1时使用的互斥锁句柄。 */
SemaphoreHandle_t g_timingMutex = NULL; /* DHT11与HC-SR04执行微秒时序时使用的互斥锁句柄。 */

/**
 * @brief 删除当前已经成功创建的全部应用资源。
 * @note 初始化中途失败时调用，避免留下只创建了一部分的资源。
 */
 
static void AppResources_DeleteAll(void)
{
    if (g_appEventQueue != NULL)
    {
        vQueueDelete(g_appEventQueue);
        g_appEventQueue = NULL;
    }

    if (g_uiQueue != NULL)
    {
        vQueueDelete(g_uiQueue);
        g_uiQueue = NULL;
    }

    if (g_indicatorQueue != NULL)
    {
        vQueueDelete(g_indicatorQueue);
        g_indicatorQueue = NULL;
    }

    if (g_storageQueue != NULL)
    {
        vQueueDelete(g_storageQueue);
        g_storageQueue = NULL;
    }

    if (g_i2c1Mutex != NULL)
    {
        vSemaphoreDelete(g_i2c1Mutex);
        g_i2c1Mutex = NULL;
    }

    if (g_timingMutex != NULL)
    {
        vSemaphoreDelete(g_timingMutex);
        g_timingMutex = NULL;
    }
}

/**
 * @brief 创建4个应用队列和2个硬件互斥锁。
 * @return 全部创建成功返回APP_STATUS_OK，任一资源创建失败返回APP_STATUS_NO_MEMORY。
 */
AppStatus_t AppResources_Init(void)
{
    /* 创建各任务之间传递数据所需的队列。 */
    g_appEventQueue = xQueueCreate(APP_EVENT_QUEUE_LENGTH, sizeof(AppEvent_t));
    g_uiQueue = xQueueCreate(APP_UI_QUEUE_LENGTH, sizeof(AppUiModel_t));
    g_indicatorQueue = xQueueCreate(APP_INDICATOR_QUEUE_LENGTH, sizeof(AppIndicatorCmd_t));
    g_storageQueue = xQueueCreate(APP_STORAGE_QUEUE_LENGTH, sizeof(AppStorageReq_t));

    /* 创建保护共享硬件资源的互斥锁。 */
    g_i2c1Mutex = xSemaphoreCreateMutex();
    g_timingMutex = xSemaphoreCreateMutex();

    /* 任一资源创建失败时，删除之前已经创建成功的资源。 */
    if ((g_appEventQueue == NULL) ||
        (g_uiQueue == NULL) ||
        (g_indicatorQueue == NULL) ||
        (g_storageQueue == NULL) ||
        (g_i2c1Mutex == NULL) ||
        (g_timingMutex == NULL))
    {
        AppResources_DeleteAll();
        return APP_STATUS_NO_MEMORY;
    }

    /* 将队列和互斥锁注册到FreeRTOS调试器可见的队列注册表。 */
    vQueueAddToRegistry(g_appEventQueue, "AppEvent");
    vQueueAddToRegistry(g_uiQueue, "UiModel");
    vQueueAddToRegistry(g_indicatorQueue, "Indicator");
    vQueueAddToRegistry(g_storageQueue, "StorageReq");
    vQueueAddToRegistry(g_i2c1Mutex, "I2C1");
    vQueueAddToRegistry(g_timingMutex, "Timing");

    return APP_STATUS_OK;
}
