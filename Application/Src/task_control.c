#include "app_tasks.h"

#include "app_config.h"
#include "app_resources.h"
#include "control_fsm.h"

/**
 * @brief 将状态机的完整UI快照发送给显示任务。
 * @param fsm 当前控制状态机上下文。
 */
static void AppControl_PublishUi(const ControlFsm_t *fsm)
{
    (void)xQueueOverwrite(g_uiQueue, &fsm->ui_model);
}

/**
 * @brief 根据状态机生成灯效命令并发送给指示灯任务。
 * @param fsm 当前控制状态机上下文。
 */
static void AppControl_PublishIndicator(const ControlFsm_t *fsm)
{
    AppIndicatorCmd_t indicator = {0}; /* 根据当前状态生成的完整RGB灯效命令。 */

    ControlFsm_BuildIndicator(fsm, &indicator);
    (void)xQueueOverwrite(g_indicatorQueue, &indicator);
}

/**
 * @brief 根据当前状态机快照生成并发送一个W25Q64存储请求。
 * @param fsm 当前控制状态机上下文。
 * @param operation 待执行的存储操作类型。
 * @param request_id 当前可用请求编号的指针，发送成功后自动加1。
 * @return 队列接收成功返回1，队列已满或参数无效返回0。
 */
static uint8_t AppControl_SendStorageRequest(const ControlFsm_t *fsm,
                                             AppStorageOperation_t operation,
                                             uint32_t *request_id)
{
    AppStorageReq_t request = {0}; /* 发送给SharedIoTask的完整存储请求。 */

    if ((fsm == NULL) || (request_id == NULL) || (operation == APP_STORAGE_OP_NONE))
    {
        return 0U;
    }

    request.operation = operation;
    request.request_id = *request_id;
    request.record.timestamp_ms = fsm->ui_model.updated_at_ms;
    request.record.state = fsm->ui_model.state;
    request.record.sensor = fsm->ui_model.sensor;
    request.record.distance = fsm->ui_model.distance;

    if (xQueueSendToBack(g_storageQueue, &request, 0U) != pdPASS)
    {
        return 0U;
    }

    (*request_id)++;
    return 1U;
}

/**
 * @brief 控制任务入口，集中处理事件并维护系统唯一状态。
 * @param argument FreeRTOS传入的任务参数，当前未使用。
 */
void AppControlTask(void *argument)
{
    ControlFsm_t fsm;                              /* 只由本任务持有和修改的控制状态机。 */
    AppEvent_t event = {0};                        /* 从应用事件队列中取出的当前事件。 */
    AppSystemState_t previous_state;               /* 处理当前事件之前的系统状态。 */
    AppStorageOperation_t manual_storage_op;       /* 用户通过红外按键触发的手动存储操作。 */
    BaseType_t receive_result;                     /* 本次从应用事件队列接收的FreeRTOS结果。 */
    uint32_t next_request_id = 1U;                 /* 分配给下一个W25Q64请求的唯一编号。 */
    uint32_t current_time_ms;                      /* 本轮控制循环的当前毫秒时间。 */
    uint32_t last_periodic_log_ms = 0U;            /* 上一条周期环境日志成功入队的毫秒时间。 */

    /* 显式标记任务参数暂未使用，避免编译器产生警告。 */
    (void)argument;

    ControlFsm_Init(&fsm);
    AppControl_PublishUi(&fsm);
    AppControl_PublishIndicator(&fsm);

    for (;;)
    {
        receive_result = xQueueReceive(g_appEventQueue,
                                       &event,
                                       pdMS_TO_TICKS(APP_CONTROL_HEARTBEAT_MS));

        if (receive_result == pdPASS)
        {
            previous_state = fsm.ui_model.state;
            ControlFsm_HandleEvent(&fsm, &event);

            /* 首次进入或在两种报警之间切换时立即写入报警日志。 */
            if ((fsm.ui_model.state != previous_state) &&
                (ControlFsm_IsAlarmState(fsm.ui_model.state) != 0U))
            {
                (void)AppControl_SendStorageRequest(&fsm,
                                                    APP_STORAGE_OP_WRITE_ALARM,
                                                    &next_request_id);
            }

            manual_storage_op = ControlFsm_TakeStorageOperation(&fsm);
            if (manual_storage_op != APP_STORAGE_OP_NONE)
            {
                (void)AppControl_SendStorageRequest(&fsm,
                                                    manual_storage_op,
                                                    &next_request_id);
            }

            AppControl_PublishUi(&fsm);
            if (fsm.ui_model.state != previous_state)
            {
                /* 只在状态变化时重发灯效，避免高频传感器事件不断重启闪烁阶段。 */
                AppControl_PublishIndicator(&fsm);
            }
        }

        current_time_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
        if ((fsm.ui_model.storage_ok != 0U) &&
            ((current_time_ms - last_periodic_log_ms) >= APP_PERIODIC_LOG_PERIOD_MS))
        {
            fsm.ui_model.updated_at_ms = current_time_ms;
            if (AppControl_SendStorageRequest(&fsm,
                                              APP_STORAGE_OP_WRITE_PERIODIC,
                                              &next_request_id) != 0U)
            {
                last_periodic_log_ms = current_time_ms;
            }
        }
    }
}
