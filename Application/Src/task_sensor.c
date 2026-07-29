#include "app_tasks.h"

#include "app_config.h"
#include "app_resources.h"
#include "driver_dht11.h"
#include "driver_light_sensor.h"
#include "driver_mpu6050.h"

/**
 * @brief 判断当前系统节拍是否已经到达指定截止节拍。
 * @param now 当前系统节拍。
 * @param deadline 等待到达的截止节拍。
 * @return 已到达返回1，尚未到达返回0；支持系统节拍回绕。
 */
static uint8_t AppSensor_TimeReached(TickType_t now, TickType_t deadline)
{
    return (int32_t)(now - deadline) >= 0 ? 1U : 0U;
}

/**
 * @brief 初始化MPU6050并检查WHO_AM_I寄存器。
 * @return 芯片地址为0x68或0x69时返回1，否则返回0。
 */
static uint8_t AppSensor_TryInitMpu6050(void)
{
    int init_result; /* MPU6050寄存器初始化函数的返回值。 */
    int device_id;   /* MPU6050的WHO_AM_I寄存器值。 */

    if (xSemaphoreTake(g_i2c1Mutex,
                       pdMS_TO_TICKS(APP_I2C_MUTEX_TIMEOUT_MS)) != pdTRUE)
    {
        return 0U;
    }

    device_id = MPU6050_GetID();

    /* WHO_AM_I有效时才写初始化寄存器，避免模块缺失时连续等待多次超时。 */
    if ((device_id == 0x68) || (device_id == 0x69))
    {
        init_result = MPU6050_Init();
    }
    else
    {
        init_result = -1;
    }

    xSemaphoreGive(g_i2c1Mutex);

    if ((init_result == 0) && ((device_id == 0x68) || (device_id == 0x69)))
    {
        return 1U;
    }

    return 0U;
}

/**
 * @brief 读取MPU6050原始值并转换成mg和度每秒。
 * @param sensor 保存换算后数据的传感器快照。
 * @return 读取成功返回0，失败返回非0值。
 */
static int AppSensor_ReadMpu6050(AppSensorData_t *sensor)
{
    int16_t raw_accel[3]; /* MPU6050输出的X、Y、Z三轴原始加速度。 */
    int16_t raw_gyro[3];  /* MPU6050输出的X、Y、Z三轴原始角速度。 */
    int read_result;      /* MPU6050驱动读取函数的返回值。 */

    if (xSemaphoreTake(g_i2c1Mutex,
                       pdMS_TO_TICKS(APP_I2C_MUTEX_TIMEOUT_MS)) != pdTRUE)
    {
        return -1;
    }

    read_result = MPU6050_ReadData(&raw_accel[0],
                                   &raw_accel[1],
                                   &raw_accel[2],
                                   &raw_gyro[0],
                                   &raw_gyro[1],
                                   &raw_gyro[2]);
    xSemaphoreGive(g_i2c1Mutex);

    if (read_result != 0)
    {
        return read_result;
    }

    /* 驱动配置为加速度±16g，对应2048 LSB/g。 */
    sensor->accel_mg[0] = (int16_t)(((int32_t)raw_accel[0] * 1000) / 2048);
    sensor->accel_mg[1] = (int16_t)(((int32_t)raw_accel[1] * 1000) / 2048);
    sensor->accel_mg[2] = (int16_t)(((int32_t)raw_accel[2] * 1000) / 2048);

    /* 驱动配置为角速度±2000度每秒，对应16.4 LSB/(度每秒)。 */
    sensor->gyro_dps[0] = (int16_t)(((int32_t)raw_gyro[0] * 10) / 164);
    sensor->gyro_dps[1] = (int16_t)(((int32_t)raw_gyro[1] * 10) / 164);
    sensor->gyro_dps[2] = (int16_t)(((int32_t)raw_gyro[2] * 10) / 164);

    return 0;
}

/**
 * @brief 读取光敏电阻ADC值。
 * @param sensor 保存光照ADC数据的传感器快照。
 * @return 读取成功返回0，失败返回非0值。
 */
static int AppSensor_ReadLight(AppSensorData_t *sensor)
{
    uint32_t light_raw; /* 光敏电阻驱动返回的32位原始ADC值。 */
    int read_result;    /* 光敏电阻驱动读取函数的返回值。 */

    read_result = LightSensor_Read(&light_raw);
    if (read_result == 0)
    {
        /* STM32F103的ADC为12位，转换为uint16_t不会丢失有效数据。 */
        sensor->light_raw = (uint16_t)light_raw;
    }

    return read_result;
}

/**
 * @brief 读取DHT11温湿度，并保护对微秒级时序敏感的访问过程。
 * @param sensor 保存温湿度数据的传感器快照。
 * @return 读取成功返回0，失败返回非0值。
 */
static int AppSensor_ReadDht11(AppSensorData_t *sensor)
{
    int humidity;    /* DHT11返回的整数相对湿度。 */
    int temperature; /* DHT11返回的整数摄氏温度。 */
    int read_result; /* DHT11驱动读取函数的返回值。 */

    if (xSemaphoreTake(g_timingMutex,
                       pdMS_TO_TICKS(APP_TIMING_MUTEX_TIMEOUT_MS)) != pdTRUE)
    {
        return -1;
    }

    /* 驱动会让出20毫秒启动等待，只在约4毫秒数据阶段保护时序。 */
    read_result = DHT11_Read(&humidity, &temperature);
    xSemaphoreGive(g_timingMutex);

    /* 无论成功还是失败都保存详细状态，供OLED直接显示故障阶段。 */
    sensor->dht11_status = (int8_t)read_result;

    if (read_result == 0)
    {
        sensor->humidity_x10 = (uint16_t)(humidity * 10);
        sensor->temperature_x10 = (int16_t)(temperature * 10);
    }

    return read_result;
}

/**
 * @brief 把当前完整传感器快照发送给控制任务。
 * @param sensor 需要发布的传感器快照。
 */
static void AppSensor_Publish(const AppSensorData_t *sensor)
{
    AppEvent_t event = {0}; /* 发送到应用事件队列的传感器更新事件。 */

    event.type = APP_EVENT_SENSOR_UPDATED;
    event.timestamp_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    event.data.sensor = *sensor;

    /* 控制任务优先级更高，正常情况下会立即取走事件；队列满时丢弃本次快照。 */
    (void)xQueueSendToBack(g_appEventQueue, &event, 0U);
}

/**
 * @brief 传感器任务入口，按照不同周期调度环境与姿态传感器。
 * @param argument FreeRTOS传入的任务参数，当前未使用。
 */
void AppSensorTask(void *argument)
{
    AppSensorData_t sensor = {0};       /* 保存最近一次成功采集的完整传感器快照。 */
    TickType_t last_wake_time;          /* 上一次基础周期唤醒的系统节拍值。 */
    TickType_t current_time;            /* 本轮调度读取的当前系统节拍。 */
    TickType_t next_mpu6050_time;       /* 下一次MPU6050采样截止节拍。 */
    TickType_t next_light_time;         /* 下一次光敏电阻采样截止节拍。 */
    TickType_t next_dht11_time;         /* 下一次DHT11采样截止节拍。 */
    TickType_t next_mpu6050_retry_time; /* MPU6050掉线后的下一次重试节拍。 */
    uint8_t mpu6050_ready;              /* MPU6050是否已通过设备ID检查。 */
    uint8_t snapshot_changed;           /* 本轮是否执行了至少一次传感器采样。 */

    /* 显式标记任务参数暂未使用，避免编译器产生警告。 */
    (void)argument;

    /* 初始化不需要共享总线的DHT11和光敏电阻。 */
    DHT11_Init();
    LightSensor_Init();
    sensor.dht11_status = (int8_t)DHT11_STATUS_NOT_READ;

    /* 初始化MPU6050并通过WHO_AM_I寄存器确认模块在线。 */
    mpu6050_ready = AppSensor_TryInitMpu6050();

    /* 安排各传感器第一次采样时间；DHT11上电后先等待稳定时间。 */
    current_time = xTaskGetTickCount();
    last_wake_time = current_time;
    next_mpu6050_time = current_time;
    next_light_time = current_time;
    next_dht11_time = current_time + pdMS_TO_TICKS(APP_DHT11_STARTUP_DELAY_MS);
    next_mpu6050_retry_time = current_time + pdMS_TO_TICKS(APP_SENSOR_RETRY_PERIOD_MS);

    for (;;)
    {
        current_time = xTaskGetTickCount();
        snapshot_changed = 0U;

        /* MPU6050掉线时每5秒尝试重新初始化一次。 */
        if ((mpu6050_ready == 0U) &&
            (AppSensor_TimeReached(current_time, next_mpu6050_retry_time) != 0U))
        {
            mpu6050_ready = AppSensor_TryInitMpu6050();
            next_mpu6050_retry_time = current_time + pdMS_TO_TICKS(APP_SENSOR_RETRY_PERIOD_MS);
        }

        /* MPU6050按照100毫秒周期采样。 */
        if ((mpu6050_ready != 0U) &&
            (AppSensor_TimeReached(current_time, next_mpu6050_time) != 0U))
        {
            if (AppSensor_ReadMpu6050(&sensor) == 0)
            {
                sensor.valid_flags |= APP_SENSOR_VALID_MPU6050;
            }
            else
            {
                sensor.valid_flags &= (uint8_t)(~APP_SENSOR_VALID_MPU6050);
                mpu6050_ready = 0U;
                next_mpu6050_retry_time = current_time + pdMS_TO_TICKS(APP_SENSOR_RETRY_PERIOD_MS);
            }

            next_mpu6050_time = current_time + pdMS_TO_TICKS(APP_MPU6050_SAMPLE_PERIOD_MS);
            snapshot_changed = 1U;
        }

        /* DHT11按照2秒周期采样，避免超过器件允许的读取频率。 */
        if (AppSensor_TimeReached(current_time, next_dht11_time) != 0U)
        {
            if (AppSensor_ReadDht11(&sensor) == 0)
            {
                sensor.valid_flags |= APP_SENSOR_VALID_DHT11;
            }
            else
            {
                sensor.valid_flags &= (uint8_t)(~APP_SENSOR_VALID_DHT11);
            }

            next_dht11_time = current_time + pdMS_TO_TICKS(APP_DHT11_SAMPLE_PERIOD_MS);
            snapshot_changed = 1U;
        }

        /* 光敏电阻按照500毫秒周期采样；放在DHT11之后，避免ADC异常拖慢温湿度读取。 */
        if (AppSensor_TimeReached(current_time, next_light_time) != 0U)
        {
            if (AppSensor_ReadLight(&sensor) == 0)
            {
                sensor.valid_flags |= APP_SENSOR_VALID_LIGHT;
            }
            else
            {
                sensor.valid_flags &= (uint8_t)(~APP_SENSOR_VALID_LIGHT);
            }

            next_light_time = current_time + pdMS_TO_TICKS(APP_LIGHT_SAMPLE_PERIOD_MS);
            snapshot_changed = 1U;
        }

        /* 只在本轮产生新采样结果时向控制任务发送一次完整快照。 */
        if (snapshot_changed != 0U)
        {
            AppSensor_Publish(&sensor);
        }

        /* 使用绝对周期延时，避免任务执行时间逐步累积成调度漂移。 */
        vTaskDelayUntil(&last_wake_time, pdMS_TO_TICKS(APP_SENSOR_BASE_PERIOD_MS));
    }
}
