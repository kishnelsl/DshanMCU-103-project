#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#define APP_VERSION_MAJOR 0U            /* 应用程序主版本号。 */
#define APP_VERSION_MINOR 2U            /* 应用程序次版本号。 */

/* 队列长度；UI队列和指示灯队列只保存一份最新状态。 */
#define APP_EVENT_QUEUE_LENGTH          16U  /* 应用事件队列最多保存16个事件。 */
#define APP_UI_QUEUE_LENGTH             1U   /* UI模型队列只保存最新的一帧数据。 */
#define APP_INDICATOR_QUEUE_LENGTH      1U   /* 指示灯命令队列只保存最新命令。 */
#define APP_STORAGE_QUEUE_LENGTH        4U   /* 存储请求队列最多缓存4个请求。 */

/* 任务栈深度的单位是StackType_t字，而不是字节；本芯片一个字为4字节。 */
#define APP_CONTROL_TASK_STACK_DEPTH    256U /* 控制任务栈：256字，即1024字节。 */
#define APP_INPUT_TASK_STACK_DEPTH      160U /* 输入任务栈：160字，即640字节。 */
#define APP_SENSOR_TASK_STACK_DEPTH     256U /* 传感器任务栈：256字，即1024字节。 */
#define APP_SHARED_IO_TASK_STACK_DEPTH  256U /* 共享IO任务栈：256字，即1024字节。 */
#define APP_DISPLAY_TASK_STACK_DEPTH    256U /* 显示任务栈：256字，即1024字节。 */
#define APP_INDICATOR_TASK_STACK_DEPTH  192U /* 指示灯任务栈：192字，即768字节。 */

/* FreeRTOS中数值越大的任务优先级越高。 */
#define APP_CONTROL_TASK_PRIORITY       4U   /* 控制任务优先级，应用层最高。 */
#define APP_INPUT_TASK_PRIORITY         3U   /* 按键、旋钮和红外输入任务优先级。 */
#define APP_SENSOR_TASK_PRIORITY        2U   /* 环境与姿态传感器任务优先级。 */
#define APP_SHARED_IO_TASK_PRIORITY     3U   /* 超声波和Flash共享IO任务优先级。 */
#define APP_DISPLAY_TASK_PRIORITY       1U   /* OLED显示任务优先级。 */
#define APP_INDICATOR_TASK_PRIORITY     1U   /* RGB和板载LED任务优先级。 */

/* 各任务的基础唤醒、采样和输出限速周期。 */
#define APP_INPUT_POLL_PERIOD_MS        20U  /* 输入设备轮询周期，单位毫秒。 */
#define APP_INPUT_DEBOUNCE_MS           40U  /* K1和EC11按键状态需稳定的消抖时间。 */
#define APP_INPUT_LONG_PRESS_MS       1000U  /* K1和EC11按键判定为长按的持续时间。 */
#define APP_IR_REPEAT_LONG_PRESS_MS    800U  /* 红外遥控器重复帧持续800毫秒后才按长按处理。 */
#define APP_INPUT_DIAGNOSTIC_PERIOD_MS 500U  /* 红外链路诊断快照发布周期，单位毫秒。 */
#define APP_SENSOR_BASE_PERIOD_MS       100U /* 传感器任务基础调度周期，单位毫秒。 */
#define APP_MPU6050_SAMPLE_PERIOD_MS    100U /* MPU6050采样周期，单位毫秒。 */
#define APP_LIGHT_SAMPLE_PERIOD_MS      500U /* 光敏电阻采样周期，单位毫秒。 */
#define APP_DHT11_STARTUP_DELAY_MS     1500U /* DHT11上电后的首次读取等待时间，单位毫秒。 */
#define APP_DHT11_SAMPLE_PERIOD_MS     2000U /* DHT11采样周期，单位毫秒。 */
#define APP_SENSOR_RETRY_PERIOD_MS     5000U /* 掉线传感器重新初始化周期，单位毫秒。 */
#define APP_SHARED_IO_PERIOD_MS         200U /* 共享IO任务基础调度周期，单位毫秒。 */
#define APP_SHARED_IO_POLL_MS            20U /* 共享IO任务检查存储请求和避障状态的周期。 */
#define APP_SHARED_IO_RETRY_MS          5000U /* HC-SR04连续失败后的慢速重试周期。 */
#define APP_SR04_FAILURE_BACKOFF_COUNT     3U /* HC-SR04连续失败达到3次后进入慢速重试。 */
#define APP_SR04_MEDIAN_WINDOW_SIZE         3U /* 超声波中值滤波窗口，固定使用最近3次有效采样。 */
#define APP_CONTROL_HEARTBEAT_MS        200U /* 控制任务无事件时检查周期日志的最长等待时间。 */
#define APP_DISPLAY_MIN_PERIOD_MS        50U /* OLED两次刷新之间的最短间隔，50毫秒对应最高20 Hz。 */
#define APP_DISPLAY_RETRY_PERIOD_MS     500U /* OLED掉线或I2C异常后的重新检测周期，单位毫秒。 */
#define APP_I2C_MUTEX_TIMEOUT_MS        100U /* 等待I2C1互斥锁的最长时间，避免任务永久阻塞。 */
#define APP_TIMING_MUTEX_TIMEOUT_MS     100U /* 等待微秒时序互斥锁的最长时间，避免任务永久阻塞。 */
#define APP_INDICATOR_DEFAULT_PHASE_MS  500U /* 灯效未指定时间时采用的默认阶段时长。 */

/* 控制状态机阈值；温湿度使用放大10倍的定点数。 */
#define APP_WARNING_TEMPERATURE_X10     350  /* 温度达到35.0摄氏度时进入环境警告。 */
#define APP_WARNING_HUMIDITY_X10        800U /* 相对湿度达到80.0%时进入环境警告。 */
#define APP_WARNING_LIGHT_RAW          3800U /* 光敏ADC值达到3800时进入环境警告，可按实机校准。 */
#define APP_INTRUSION_DISTANCE_MM       300U /* 布防后距离小于等于300毫米时判定入侵。 */
#define APP_MOTION_ACCEL_DELTA_MG       500  /* 相邻两次采样单轴加速度变化阈值，单位mg。 */
#define APP_COLLISION_ACCEL_MG         1800  /* 单轴加速度绝对值超过该值时判定冲击。 */
#define APP_MOTION_GYRO_DPS             120  /* 单轴角速度绝对值超过该值时判定运动。 */

/* W25Q64日志使用的执行周期和地址区域。 */
#define APP_STORAGE_REQUIRED               0U /* W25Q64为可选模块，缺失时不阻止主系统运行。 */
#define APP_PERIODIC_LOG_PERIOD_MS    60000UL /* 正常运行时每60秒写入一条环境日志。 */
#define APP_LOG_FLASH_OFFSET             0UL /* 日志区从W25Q64的0地址开始。 */
#define APP_LOG_FLASH_SIZE            4096UL /* 日志区使用一个4 KB擦除扇区。 */

#define APP_RGB_RED                     0x00FF0000UL /* RGB红色，格式为0x00RRGGBB。 */
#define APP_RGB_GREEN                   0x0000FF00UL /* RGB绿色，格式为0x00RRGGBB。 */
#define APP_RGB_BLUE                    0x000000FFUL /* RGB蓝色，格式为0x00RRGGBB。 */
#define APP_RGB_YELLOW                  0x00FFFF00UL /* RGB黄色，格式为0x00RRGGBB。 */
#define APP_RGB_PURPLE                  0x00FF00FFUL /* RGB紫色，格式为0x00RRGGBB。 */

#endif /* APP_CONFIG_H */
