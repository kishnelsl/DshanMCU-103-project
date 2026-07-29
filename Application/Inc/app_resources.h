#ifndef APP_RESOURCES_H
#define APP_RESOURCES_H

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"

#include "app_types.h"

#ifdef __cplusplus
extern "C" {
#endif

extern QueueHandle_t g_appEventQueue;  /* 各输入任务向控制任务发送事件的队列句柄。 */
extern QueueHandle_t g_uiQueue;        /* 控制任务向显示任务发送完整UI模型的队列句柄。 */
extern QueueHandle_t g_indicatorQueue; /* 控制任务向指示灯任务发送灯效命令的队列句柄。 */
extern QueueHandle_t g_storageQueue;   /* 控制任务向共享IO任务发送Flash请求的队列句柄。 */

extern SemaphoreHandle_t g_i2c1Mutex;  /* OLED与MPU6050共用I2C1时使用的互斥锁句柄。 */
extern SemaphoreHandle_t g_timingMutex;/* DHT11与HC-SR04进行微秒时序操作时使用的互斥锁句柄。 */

/**
 * @brief 创建应用层所需的4个队列和2个互斥锁。
 * @return 创建成功返回APP_STATUS_OK，内存不足返回APP_STATUS_NO_MEMORY。
 */
AppStatus_t AppResources_Init(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_RESOURCES_H */
