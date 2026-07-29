#include "app_tasks.h"

#include "app_config.h"
#include "app_resources.h"
#include "driver_ir_obstacle.h"
#include "driver_spiflash_w25q64.h"
#include "driver_timer.h"
#include "driver_ultrasonic_sr04.h"
#include "stm32f1xx_hal.h"

#define APP_SHARED_PB9_PORT GPIOB                /* HC-SR04 TRIG与W25Q64 CS共用的GPIO端口。 */
#define APP_SHARED_PB9_PIN GPIO_PIN_9            /* HC-SR04 TRIG与W25Q64 CS共用的GPIO引脚。 */
#define APP_LOG_RECORD_MAGIC 0x534C4F47UL        /* 日志记录有效标记，ASCII含义为SLOG。 */
#define APP_LOG_CHECKSUM_SEED 2166136261UL       /* FNV-1a校验的32位初始值。 */
#define APP_LOG_CHECKSUM_PRIME 16777619UL        /* FNV-1a校验的32位素数乘数。 */
#define APP_W25Q64_INVALID_ID_LOW 0x000000UL      /* SPI读回全零时的无效JEDEC ID。 */
#define APP_W25Q64_INVALID_ID_HIGH 0xFFFFFFUL     /* SPI悬空读回全一时的无效JEDEC ID。 */
#define APP_W25Q64_CAPACITY_CODE 0x17UL           /* W25Q64的JEDEC容量码，表示64 Mbit。 */

/* 实际写入W25Q64的定长日志包装结构。 */
typedef struct
{
    uint32_t magic;          /* 记录有效标记，必须等于APP_LOG_RECORD_MAGIC。 */
    uint32_t sequence;       /* 使用存储请求编号作为的日志序号。 */
    AppLogRecord_t record;   /* 控制任务提交的完整环境或报警快照。 */
    uint32_t checksum;       /* 前面所有字节的FNV-1a校验值。 */
} AppStoredLog_t;

/**
 * @brief 判断当前系统节拍是否已经到达指定截止节拍。
 * @param now 当前FreeRTOS系统节拍。
 * @param deadline 待到达的截止节拍。
 * @return 已到达返回1，否则返回0；支持节拍回绕。
 */
static uint8_t AppSharedIo_TimeReached(TickType_t now, TickType_t deadline)
{
    return (int32_t)(now - deadline) >= 0 ? 1U : 0U;
}

/**
 * @brief 计算存储日志中除checksum成员之外的FNV-1a校验值。
 * @param stored_log 待计算校验值的存储日志。
 * @return 计算得到的32位校验值。
 */
static uint32_t AppSharedIo_CalculateChecksum(const AppStoredLog_t *stored_log)
{
    const uint8_t *bytes = (const uint8_t *)stored_log; /* 把日志前半部分视为连续字节数组。 */
    uint32_t checksum = APP_LOG_CHECKSUM_SEED;          /* 逐字节累计的FNV-1a校验值。 */
    uint32_t byte_index;                                /* 当前参与校验的字节索引。 */
    const uint32_t checked_size =                       /* 不包含checksum成员的字节数。 */
        (uint32_t)(sizeof(AppStoredLog_t) - sizeof(stored_log->checksum));

    for (byte_index = 0U; byte_index < checked_size; byte_index++)
    {
        checksum ^= bytes[byte_index];
        checksum *= APP_LOG_CHECKSUM_PRIME;
    }

    return checksum;
}

/**
 * @brief 判断从Flash读出的日志包是否完整有效。
 * @param stored_log 待检查的存储日志。
 * @return 标记和校验都正确返回1，否则返回0。
 */
static uint8_t AppSharedIo_IsStoredLogValid(const AppStoredLog_t *stored_log)
{
    if (stored_log->magic != APP_LOG_RECORD_MAGIC)
    {
        return 0U;
    }

    return stored_log->checksum == AppSharedIo_CalculateChecksum(stored_log) ? 1U : 0U;
}

/**
 * @brief 短暂拉高PB9使W25Q64完成片选释放，然后进入Flash操作模式。
 */
static void AppSharedIo_EnterFlashMode(void)
{
    HAL_GPIO_WritePin(APP_SHARED_PB9_PORT, APP_SHARED_PB9_PIN, GPIO_PIN_SET);
    udelay(2);
}

/**
 * @brief 结束Flash操作后拉低PB9，恢复HC-SR04 TRIG的低电平空闲状态。
 */
static void AppSharedIo_LeaveFlashMode(void)
{
    udelay(2);
    HAL_GPIO_WritePin(APP_SHARED_PB9_PORT, APP_SHARED_PB9_PIN, GPIO_PIN_RESET);
}

/**
 * @brief 扫描日志扇区，找到第一个尚未写入的记录位置。
 * @param next_offset 用于保存下一条日志Flash地址的指针。
 * @return 扫描成功返回APP_STATUS_OK，读取或校验失败返回APP_STATUS_ERROR。
 */
static AppStatus_t AppSharedIo_FindNextLogOffset(uint32_t *next_offset)
{
    AppStoredLog_t stored_log = {0}; /* 扫描时每次读取的一条定长日志。 */
    uint32_t offset;                 /* 当前正在检查的Flash地址。 */
    const uint32_t log_end =         /* 日志扇区结束后的第一个Flash地址。 */
        APP_LOG_FLASH_OFFSET + APP_LOG_FLASH_SIZE;

    if (next_offset == NULL)
    {
        return APP_STATUS_INVALID_ARGUMENT;
    }

    for (offset = APP_LOG_FLASH_OFFSET;
         (offset + sizeof(stored_log)) <= log_end;
         offset += (uint32_t)sizeof(stored_log))
    {
        if (W25Q64_Read(offset, (uint8_t *)&stored_log, sizeof(stored_log)) != (int)sizeof(stored_log))
        {
            return APP_STATUS_ERROR;
        }

        if (stored_log.magic == 0xFFFFFFFFUL)
        {
            *next_offset = offset;
            return APP_STATUS_OK;
        }

        if (AppSharedIo_IsStoredLogValid(&stored_log) == 0U)
        {
            return APP_STATUS_ERROR;
        }
    }

    *next_offset = log_end;
    return APP_STATUS_OK;
}

/**
 * @brief 检查W25Q64设备ID并定位日志写入位置。
 * @param next_offset 用于保存下一条日志Flash地址的指针。
 * @return Flash可用返回APP_STATUS_OK，否则返回APP_STATUS_ERROR。
 */
static AppStatus_t AppSharedIo_InitStorage(uint32_t *next_offset)
{
    uint32_t jedec_id = 0U; /* W25Q64返回的24位JEDEC设备标识。 */
    AppStatus_t status;     /* 日志区扫描的应用层返回状态。 */

    AppSharedIo_EnterFlashMode();
    W25Q64_Init();

    if ((W25Q64_ReadID(&jedec_id) != 0) ||
        (jedec_id == APP_W25Q64_INVALID_ID_LOW) ||
        (jedec_id == APP_W25Q64_INVALID_ID_HIGH) ||
        ((jedec_id & 0xFFUL) != APP_W25Q64_CAPACITY_CODE))
    {
        AppSharedIo_LeaveFlashMode();
        return APP_STATUS_ERROR;
    }

    status = AppSharedIo_FindNextLogOffset(next_offset);
    AppSharedIo_LeaveFlashMode();
    return status;
}

/**
 * @brief 将一条日志写入Flash并立即回读校验。
 * @param request 控制任务发送的存储请求。
 * @param next_offset 下一条日志的当前写入地址，成功后自动前移。
 * @return 写入并校验成功返回APP_STATUS_OK，否则返回APP_STATUS_ERROR。
 */
static AppStatus_t AppSharedIo_WriteLog(const AppStorageReq_t *request,
                                        uint32_t *next_offset)
{
    AppStoredLog_t stored_log = {0}; /* 封装标记、序号和校验值后的待写日志。 */
    AppStoredLog_t verify_log = {0}; /* 写入后从Flash回读的校验日志。 */
    const uint32_t log_end =         /* 日志扇区结束后的第一个Flash地址。 */
        APP_LOG_FLASH_OFFSET + APP_LOG_FLASH_SIZE;

    if ((request == NULL) || (next_offset == NULL))
    {
        return APP_STATUS_INVALID_ARGUMENT;
    }

    if ((*next_offset + sizeof(stored_log)) > log_end)
    {
        if (W25Q64_Erase(APP_LOG_FLASH_OFFSET, APP_LOG_FLASH_SIZE) != (int)APP_LOG_FLASH_SIZE)
        {
            return APP_STATUS_ERROR;
        }

        *next_offset = APP_LOG_FLASH_OFFSET;
    }

    stored_log.magic = APP_LOG_RECORD_MAGIC;
    stored_log.sequence = request->request_id;
    stored_log.record = request->record;
    stored_log.checksum = AppSharedIo_CalculateChecksum(&stored_log);

    if (W25Q64_Write(*next_offset,
                     (uint8_t *)&stored_log,
                     sizeof(stored_log)) != (int)sizeof(stored_log))
    {
        return APP_STATUS_ERROR;
    }

    if (W25Q64_Read(*next_offset,
                    (uint8_t *)&verify_log,
                    sizeof(verify_log)) != (int)sizeof(verify_log))
    {
        return APP_STATUS_ERROR;
    }

    if ((verify_log.sequence != stored_log.sequence) ||
        (AppSharedIo_IsStoredLogValid(&verify_log) == 0U))
    {
        return APP_STATUS_ERROR;
    }

    *next_offset += (uint32_t)sizeof(stored_log);
    return APP_STATUS_OK;
}

/**
 * @brief 执行一个存储请求，必要时重新检测W25Q64。
 * @param request 待执行的存储请求。
 * @param storage_ready Flash当前是否可用的状态指针。
 * @param next_offset 下一条日志的Flash写入地址指针。
 * @return 请求成功返回APP_STATUS_OK，否则返回APP_STATUS_ERROR。
 */
static AppStatus_t AppSharedIo_ExecuteStorage(const AppStorageReq_t *request,
                                              uint8_t *storage_ready,
                                              uint32_t *next_offset)
{
    AppStatus_t status = APP_STATUS_ERROR; /* 当前存储操作的执行状态。 */
    AppStoredLog_t latest_log = {0};       /* 读取最近日志时使用的临时缓冲区。 */
    uint32_t jedec_id = 0U;                /* 手动擦除恢复路径中读取的W25Q64 JEDEC ID。 */

    if ((request == NULL) || (storage_ready == NULL) || (next_offset == NULL))
    {
        return APP_STATUS_INVALID_ARGUMENT;
    }

    if (*storage_ready == 0U)
    {
        /* 即使日志区已损坏无法通过扫描，C键仍应允许在ID有效时擦除恢复。 */
        if (request->operation == APP_STORAGE_OP_ERASE_LOG)
        {
            AppSharedIo_EnterFlashMode();
            W25Q64_Init();
            if ((W25Q64_ReadID(&jedec_id) == 0) &&
                (jedec_id != APP_W25Q64_INVALID_ID_LOW) &&
                (jedec_id != APP_W25Q64_INVALID_ID_HIGH) &&
                ((jedec_id & 0xFFUL) == APP_W25Q64_CAPACITY_CODE) &&
                (W25Q64_Erase(APP_LOG_FLASH_OFFSET, APP_LOG_FLASH_SIZE) ==
                 (int)APP_LOG_FLASH_SIZE))
            {
                *next_offset = APP_LOG_FLASH_OFFSET;
                *storage_ready = 1U;
                AppSharedIo_LeaveFlashMode();
                return APP_STATUS_OK;
            }

            AppSharedIo_LeaveFlashMode();
            return APP_STATUS_ERROR;
        }

        *storage_ready = AppSharedIo_InitStorage(next_offset) == APP_STATUS_OK ? 1U : 0U;
        if (*storage_ready == 0U)
        {
            return APP_STATUS_ERROR;
        }
    }

    AppSharedIo_EnterFlashMode();

    switch (request->operation)
    {
        case APP_STORAGE_OP_WRITE_PERIODIC:
        case APP_STORAGE_OP_WRITE_ALARM:
            status = AppSharedIo_WriteLog(request, next_offset);
            break;

        case APP_STORAGE_OP_READ_LATEST:
            if (*next_offset == APP_LOG_FLASH_OFFSET)
            {
                status = APP_STATUS_OK;
            }
            else if (W25Q64_Read(*next_offset - (uint32_t)sizeof(latest_log),
                                 (uint8_t *)&latest_log,
                                 sizeof(latest_log)) == (int)sizeof(latest_log))
            {
                status = AppSharedIo_IsStoredLogValid(&latest_log) != 0U ?
                         APP_STATUS_OK : APP_STATUS_ERROR;
            }
            break;

        case APP_STORAGE_OP_ERASE_LOG:
            if (W25Q64_Erase(APP_LOG_FLASH_OFFSET, APP_LOG_FLASH_SIZE) ==
                (int)APP_LOG_FLASH_SIZE)
            {
                *next_offset = APP_LOG_FLASH_OFFSET;
                status = APP_STATUS_OK;
            }
            break;

        default:
            status = APP_STATUS_INVALID_ARGUMENT;
            break;
    }

    AppSharedIo_LeaveFlashMode();
    if (status != APP_STATUS_OK)
    {
        *storage_ready = 0U;
    }

    return status;
}

/**
 * @brief 向控制任务发送W25Q64初始化或请求执行结果。
 * @param request_id 对应请求编号，初始化结果使用0。
 * @param operation 本次完成的存储操作类型。
 * @param status 本次操作的应用层返回状态。
 */
static void AppSharedIo_PublishStorageResult(uint32_t request_id,
                                             AppStorageOperation_t operation,
                                             AppStatus_t status)
{
    AppEvent_t event = {0}; /* 待发送到控制任务的存储结果事件。 */

    event.type = APP_EVENT_STORAGE_RESULT;
    event.timestamp_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    event.data.storage.request_id = request_id;
    event.data.storage.operation = operation;
    event.data.storage.status = status;
    (void)xQueueSendToBack(g_appEventQueue, &event, 0U);
}

/**
 * @brief 向控制任务发送HC-SR04距离快照。
 * @param distance 最新的距离和红外避障状态。
 */
static void AppSharedIo_PublishDistance(const AppDistanceData_t *distance)
{
    AppEvent_t event = {0}; /* 待发送到控制任务的距离更新事件。 */

    event.type = APP_EVENT_DISTANCE_UPDATED;
    event.timestamp_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    event.data.distance = *distance;
    (void)xQueueSendToBack(g_appEventQueue, &event, 0U);
}

/**
 * @brief 向控制任务发送红外避障状态变化事件。
 * @param distance 包含最新避障状态的距离快照。
 */
static void AppSharedIo_PublishObstacle(const AppDistanceData_t *distance)
{
    AppEvent_t event = {0}; /* 待发送到控制任务的避障变化事件。 */

    event.type = APP_EVENT_OBSTACLE_CHANGED;
    event.timestamp_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    event.data.distance = *distance;
    (void)xQueueSendToBack(g_appEventQueue, &event, 0U);
}

/**
 * @brief 在微秒时序互斥保护下读取HC-SR04距离。
 * @param distance 用于保存距离数据和有效状态的快照。
 * @return 距离有效返回1，超时或互斥锁获取失败返回0。
 */
static uint8_t AppSharedIo_ReadDistance(AppDistanceData_t *distance)
{
    uint32_t distance_cm = 0U; /* HC-SR04驱动返回的厘米整数距离。 */
    int read_result;           /* HC-SR04距离读取函数的返回值。 */
    UBaseType_t original_priority; /* 进入微秒测宽前的共享IO任务优先级。 */

    if (xSemaphoreTake(g_timingMutex,
                       pdMS_TO_TICKS(APP_TIMING_MUTEX_TIMEOUT_MS)) != pdTRUE)
    {
        distance->valid = 0U;
        return 0U;
    }

    /* PB9可能停留在Flash片选高电平，先拉低2微秒再产生有效TRIG上升沿。 */
    HAL_GPIO_WritePin(APP_SHARED_PB9_PORT, APP_SHARED_PB9_PIN, GPIO_PIN_RESET);
    udelay(2);

    /* 短暂提高当前任务优先级，防止同级任务切换把回波宽度多算约1毫秒。 */
    original_priority = uxTaskPriorityGet(NULL);
    vTaskPrioritySet(NULL, APP_CONTROL_TASK_PRIORITY + 1U);
    read_result = SR04_Read(&distance_cm);
    vTaskPrioritySet(NULL, original_priority);
    xSemaphoreGive(g_timingMutex);

    /* SR04_Read结束时TRIG保持低电平，同时作为下次Flash操作前的PB9空闲状态。 */
    if ((read_result == 0) && (distance_cm <= 6553U))
    {
        distance->distance_mm = (uint16_t)(distance_cm * 10U);
        distance->valid = 1U;
        return 1U;
    }
    else
    {
        distance->valid = 0U;
        return 0U;
    }
}

/**
 * @brief 从三个HC-SR04距离值中取中值，用于去掉单次异常毛刺。
 * @param first_mm 第一个毫米距离。
 * @param second_mm 第二个毫米距离。
 * @param third_mm 第三个毫米距离。
 * @return 三个输入值中位于中间的距离。
 */
static uint16_t AppSharedIo_Median3(uint16_t first_mm,
                                    uint16_t second_mm,
                                    uint16_t third_mm)
{
    if (((first_mm >= second_mm) && (first_mm <= third_mm)) ||
        ((first_mm >= third_mm) && (first_mm <= second_mm)))
    {
        return first_mm;
    }

    if (((second_mm >= first_mm) && (second_mm <= third_mm)) ||
        ((second_mm >= third_mm) && (second_mm <= first_mm)))
    {
        return second_mm;
    }

    return third_mm;
}

/**
 * @brief 对HC-SR04距离做三点中值滤波，避免改变真实距离尺度。
 * @param raw_mm 本次测得的原始毫米距离。
 * @param history_mm 最近几次有效毫米距离的环形缓冲区。
 * @param sample_count 当前历史缓冲区中已有的有效采样数量。
 * @param write_index 下一次写入历史缓冲区的位置。
 * @return 本次发布给控制任务的毫米距离。
 */
static uint16_t AppSharedIo_FilterDistance(uint16_t raw_mm,
                                           uint16_t history_mm[APP_SR04_MEDIAN_WINDOW_SIZE],
                                           uint8_t *sample_count,
                                           uint8_t *write_index)
{
    uint32_t sum_mm = 0U; /* 历史不足3点时用于计算平均值的距离总和。 */
    uint8_t index;        /* 遍历历史缓冲区时使用的索引。 */

    history_mm[*write_index] = raw_mm;
    *write_index = (uint8_t)((*write_index + 1U) % APP_SR04_MEDIAN_WINDOW_SIZE);
    if (*sample_count < APP_SR04_MEDIAN_WINDOW_SIZE)
    {
        (*sample_count)++;
    }

    if (*sample_count >= APP_SR04_MEDIAN_WINDOW_SIZE)
    {
        return AppSharedIo_Median3(history_mm[0], history_mm[1], history_mm[2]);
    }

    for (index = 0U; index < *sample_count; index++)
    {
        sum_mm += history_mm[index];
    }

    return (uint16_t)((sum_mm + ((uint32_t)(*sample_count) / 2U)) /
                      (uint32_t)(*sample_count));
}

/**
 * @brief 共享IO任务入口，串行处理HC-SR04、红外避障和W25Q64。
 * @param argument FreeRTOS传入的任务参数，当前未使用。
 */
void AppSharedIoTask(void *argument)
{
    AppStorageReq_t request = {0};       /* 从存储请求队列取出的当前操作请求。 */
    AppDistanceData_t distance = {0};    /* 最新HC-SR04距离和红外避障快照。 */
    AppStatus_t storage_status;          /* W25Q64初始化或当前请求的执行状态。 */
    TickType_t current_time;             /* 本轮调度读取的当前系统节拍。 */
    TickType_t next_distance_time;       /* 下一次HC-SR04采样的截止节拍。 */
    uint32_t next_log_offset = APP_LOG_FLASH_OFFSET; /* 下一条日志的Flash写入地址。 */
    uint8_t storage_ready;               /* W25Q64设备ID和日志区是否检查通过。 */
    uint8_t previous_obstacle;           /* 上一轮已发布的红外避障状态。 */
    uint8_t current_obstacle;            /* 本轮读取的红外避障状态。 */
    uint8_t distance_failure_count = 0U; /* HC-SR04当前连续超时失败次数。 */
    uint8_t distance_sample_count = 0U;  /* 超声波滤波历史中的有效采样数量。 */
    uint8_t distance_write_index = 0U;   /* 超声波滤波历史下一次写入位置。 */
    uint16_t distance_history_mm[APP_SR04_MEDIAN_WINDOW_SIZE] = {0U}; /* 超声波最近有效距离历史。 */

    /* 显式标记任务参数暂未使用，避免编译器产生警告。 */
    (void)argument;

    SR04_Init();
    IRObstacle_Init();
    storage_status = AppSharedIo_InitStorage(&next_log_offset);
    storage_ready = storage_status == APP_STATUS_OK ? 1U : 0U;
    AppSharedIo_PublishStorageResult(0U, APP_STORAGE_OP_NONE, storage_status);

    current_obstacle = IRObstacle_Read() == 0 ? 1U : 0U;
    previous_obstacle = current_obstacle;
    distance.obstacle_detected = current_obstacle;
    AppSharedIo_PublishObstacle(&distance);

    current_time = xTaskGetTickCount();
    next_distance_time = current_time;

    for (;;)
    {
        if (xQueueReceive(g_storageQueue,
                          &request,
                          pdMS_TO_TICKS(APP_SHARED_IO_POLL_MS)) == pdPASS)
        {
            storage_status = AppSharedIo_ExecuteStorage(&request,
                                                        &storage_ready,
                                                        &next_log_offset);
            AppSharedIo_PublishStorageResult(request.request_id,
                                             request.operation,
                                             storage_status);
        }

        current_obstacle = IRObstacle_Read() == 0 ? 1U : 0U;
        distance.obstacle_detected = current_obstacle;
        if (current_obstacle != previous_obstacle)
        {
            previous_obstacle = current_obstacle;
            AppSharedIo_PublishObstacle(&distance);
        }

        current_time = xTaskGetTickCount();
        if (AppSharedIo_TimeReached(current_time, next_distance_time) != 0U)
        {
            if (AppSharedIo_ReadDistance(&distance) != 0U)
            {
                distance.distance_mm = AppSharedIo_FilterDistance(distance.distance_mm,
                                                                  distance_history_mm,
                                                                  &distance_sample_count,
                                                                  &distance_write_index);
                distance_failure_count = 0U;
                next_distance_time = current_time + pdMS_TO_TICKS(APP_SHARED_IO_PERIOD_MS);
            }
            else
            {
                if (distance_failure_count < APP_SR04_FAILURE_BACKOFF_COUNT)
                {
                    distance_failure_count++;
                }

                if (distance_failure_count >= APP_SR04_FAILURE_BACKOFF_COUNT)
                {
                    distance_sample_count = 0U;
                    distance_write_index = 0U;
                    next_distance_time = current_time + pdMS_TO_TICKS(APP_SHARED_IO_RETRY_MS);
                }
                else
                {
                    next_distance_time = current_time + pdMS_TO_TICKS(APP_SHARED_IO_PERIOD_MS);
                }
            }

            AppSharedIo_PublishDistance(&distance);
        }
    }
}
