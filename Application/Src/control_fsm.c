#include "control_fsm.h"

#include <stddef.h>

#include "app_config.h"

#define APP_UI_PAGE_COUNT 4           /* OLED用户界面的总页数。 */
#define APP_IR_KEY_POWER 0xA2U        /* 红外遥控器Power按键命令码。 */
#define APP_IR_KEY_MENU 0xE2U         /* 红外遥控器Menu按键命令码。 */
#define APP_IR_KEY_TEST 0x22U         /* 红外遥控器Test按键命令码。 */
#define APP_IR_KEY_RETURN 0xC2U       /* 红外遥控器Return按键命令码。 */
#define APP_IR_KEY_LEFT 0xE0U         /* 红外遥控器Left按键命令码。 */
#define APP_IR_KEY_PLAY 0xA8U         /* 红外遥控器Play按键命令码。 */
#define APP_IR_KEY_RIGHT 0x90U        /* 红外遥控器Right按键命令码。 */
#define APP_IR_KEY_CLEAR 0xB0U        /* 红外遥控器C按键命令码。 */

/**
 * @brief 计算一个16位有符号整数的非负绝对值。
 * @param value 待计算绝对值的整数。
 * @return 使用32位整数表示的非负绝对值。
 */
static int32_t ControlFsm_Abs16(int16_t value)
{
    return value < 0 ? -(int32_t)value : (int32_t)value;
}

/**
 * @brief 清除所有锁存安防报警。
 * @param fsm 当前控制状态机上下文。
 */
static void ControlFsm_ClearAlarms(ControlFsm_t *fsm)
{
    fsm->intrusion_latched = 0U;
    fsm->motion_latched = 0U;
}

/**
 * @brief 设置布防状态，撤防时同时清除报警锁存。
 * @param fsm 当前控制状态机上下文。
 * @param armed 目标布防状态，1表示布防，0表示撤防。
 */
static void ControlFsm_SetArmed(ControlFsm_t *fsm, uint8_t armed)
{
    fsm->ui_model.armed = armed != 0U ? 1U : 0U;
    if (fsm->ui_model.armed == 0U)
    {
        ControlFsm_ClearAlarms(fsm);
    }
    else
    {
        fsm->ui_model.page = APP_UI_PAGE_SECURITY;
    }
}

/**
 * @brief 按给定格数循环切换OLED页面。
 * @param fsm 当前控制状态机上下文。
 * @param steps 页面移动格数，正数向后，负数向前。
 */
static void ControlFsm_MovePage(ControlFsm_t *fsm, int32_t steps)
{
    int32_t page = (int32_t)fsm->ui_model.page + steps; /* 加上旋转格数后尚未回绕的页面编号。 */

    while (page < 0)
    {
        page += APP_UI_PAGE_COUNT;
    }

    page %= APP_UI_PAGE_COUNT;
    fsm->ui_model.page = (AppUiPage_t)page;
}

/**
 * @brief 根据当前温湿度和光照快照计算环境警告标志。
 * @param fsm 当前控制状态机上下文。
 */
static void ControlFsm_UpdateEnvironmentWarning(ControlFsm_t *fsm)
{
    uint8_t warning = 0U; /* 当前传感器快照是否至少有一项越界。 */

    if ((fsm->ui_model.sensor.valid_flags & APP_SENSOR_VALID_DHT11) != 0U)
    {
        if ((fsm->ui_model.sensor.temperature_x10 >= APP_WARNING_TEMPERATURE_X10) ||
            (fsm->ui_model.sensor.humidity_x10 >= APP_WARNING_HUMIDITY_X10))
        {
            warning = 1U;
        }
    }

    if (((fsm->ui_model.sensor.valid_flags & APP_SENSOR_VALID_LIGHT) != 0U) &&
        (fsm->ui_model.sensor.light_raw >= APP_WARNING_LIGHT_RAW))
    {
        warning = 1U;
    }

    fsm->environment_warning = warning;
}

/**
 * @brief 检查最新MPU6050快照是否表示明显移动或碰撞。
 * @param fsm 当前控制状态机上下文。
 * @return 检测到移动或碰撞返回1，否则返回0。
 */
static uint8_t ControlFsm_DetectMotion(ControlFsm_t *fsm)
{
    uint8_t axis;              /* 当前检查的MPU6050轴索引。 */
    uint8_t motion = 0U;       /* 本次快照是否检测到移动或碰撞。 */
    int32_t acceleration_delta; /* 当前轴与上次采样的加速度差值绝对值。 */

    if ((fsm->ui_model.sensor.valid_flags & APP_SENSOR_VALID_MPU6050) == 0U)
    {
        fsm->has_previous_accel = 0U;
        return 0U;
    }

    for (axis = 0U; axis < 3U; axis++)
    {
        if ((ControlFsm_Abs16(fsm->ui_model.sensor.accel_mg[axis]) >= APP_COLLISION_ACCEL_MG) ||
            (ControlFsm_Abs16(fsm->ui_model.sensor.gyro_dps[axis]) >= APP_MOTION_GYRO_DPS))
        {
            motion = 1U;
        }

        if (fsm->has_previous_accel != 0U)
        {
            acceleration_delta = (int32_t)fsm->ui_model.sensor.accel_mg[axis] -
                                 (int32_t)fsm->previous_accel_mg[axis];
            if (acceleration_delta < 0)
            {
                acceleration_delta = -acceleration_delta;
            }

            if (acceleration_delta >= APP_MOTION_ACCEL_DELTA_MG)
            {
                motion = 1U;
            }
        }

        fsm->previous_accel_mg[axis] = fsm->ui_model.sensor.accel_mg[axis];
    }

    fsm->has_previous_accel = 1U;
    return motion;
}

/**
 * @brief 根据布防、报警锁存、存储和环境标志选择唯一系统状态。
 * @param fsm 当前控制状态机上下文。
 */
static void ControlFsm_RecalculateState(ControlFsm_t *fsm)
{
    if ((fsm->ui_model.armed != 0U) && (fsm->intrusion_latched != 0U))
    {
        fsm->ui_model.state = APP_STATE_INTRUSION_ALARM;
    }
    else if ((fsm->ui_model.armed != 0U) && (fsm->motion_latched != 0U))
    {
        fsm->ui_model.state = APP_STATE_MOTION_ALARM;
    }
    else if ((APP_STORAGE_REQUIRED != 0U) && (fsm->ui_model.storage_ok == 0U))
    {
        fsm->ui_model.state = APP_STATE_STORAGE_FAULT;
    }
    else if (fsm->environment_warning != 0U)
    {
        fsm->ui_model.state = APP_STATE_ENV_WARNING;
    }
    else if (fsm->ui_model.armed != 0U)
    {
        fsm->ui_model.state = APP_STATE_ARMED;
    }
    else
    {
        fsm->ui_model.state = APP_STATE_DISARMED;
    }
}

/**
 * @brief 处理K1或EC11按键的短按和长按操作。
 * @param fsm 当前控制状态机上下文。
 * @param source 输入来源，APP_INPUT_K1或APP_INPUT_ENCODER_BUTTON。
 * @param action 已经消抖的按键动作。
 */
static void ControlFsm_HandleButton(ControlFsm_t *fsm, uint8_t source, int32_t action)
{
    if (action == APP_BUTTON_LONG_PRESSED)
    {
        ControlFsm_SetArmed(fsm, 0U);
        fsm->ui_model.page = APP_UI_PAGE_HOME;
        return;
    }

    if (action != APP_BUTTON_PRESSED)
    {
        return;
    }

    if (source == APP_INPUT_K1)
    {
        ControlFsm_SetArmed(fsm, fsm->ui_model.armed == 0U ? 1U : 0U);
    }
    else if (source == APP_INPUT_ENCODER_BUTTON)
    {
        ControlFsm_MovePage(fsm, 1);
    }
}

/**
 * @brief 处理红外遥控器按键映射。
 * @param fsm 当前控制状态机上下文。
 * @param command 已解析的红外按键命令码。
 * @param repeat 是否为长按重复帧。
 */
static void ControlFsm_HandleIr(ControlFsm_t *fsm, uint8_t command, uint8_t repeat)
{
    /* 长按重复帧只允许连续翻页，避免Power或Play反复切换布防状态。 */
    if (repeat != 0U)
    {
        if (command == APP_IR_KEY_LEFT)
        {
            ControlFsm_MovePage(fsm, -1);
        }
        else if (command == APP_IR_KEY_RIGHT)
        {
            ControlFsm_MovePage(fsm, 1);
        }
        return;
    }

    switch (command)
    {
        case APP_IR_KEY_POWER:
        case APP_IR_KEY_PLAY:
            ControlFsm_SetArmed(fsm, fsm->ui_model.armed == 0U ? 1U : 0U);
            break;

        case APP_IR_KEY_MENU:
        case APP_IR_KEY_RIGHT:
            ControlFsm_MovePage(fsm, 1);
            break;

        case APP_IR_KEY_LEFT:
            ControlFsm_MovePage(fsm, -1);
            break;

        case APP_IR_KEY_RETURN:
            ControlFsm_SetArmed(fsm, 0U);
            fsm->ui_model.page = APP_UI_PAGE_HOME;
            break;

        case APP_IR_KEY_TEST:
            ControlFsm_ClearAlarms(fsm);
            fsm->pending_storage_op = APP_STORAGE_OP_READ_LATEST;
            break;

        case APP_IR_KEY_CLEAR:
            fsm->pending_storage_op = APP_STORAGE_OP_ERASE_LOG;
            break;

        default:
            break;
    }
}

/**
 * @brief 初始化控制状态机的状态、页面和检测基线。
 * @param fsm 待初始化的控制状态机上下文。
 */
void ControlFsm_Init(ControlFsm_t *fsm)
{
    uint8_t *bytes;       /* 用于逐字节清空状态机上下文的指针。 */
    uint32_t byte_index;  /* 当前清空的上下文字节索引。 */

    if (fsm == NULL)
    {
        return;
    }

    bytes = (uint8_t *)fsm;
    for (byte_index = 0U; byte_index < sizeof(*fsm); byte_index++)
    {
        bytes[byte_index] = 0U;
    }

    fsm->ui_model.state = APP_STATE_DISARMED;
    fsm->ui_model.page = APP_UI_PAGE_HOME;
    fsm->ui_model.storage_ok = 0U;
    fsm->pending_storage_op = APP_STORAGE_OP_NONE;
}

/**
 * @brief 处理一个应用事件并重新计算系统状态。
 * @param fsm 由ControlTask唯一持有的状态机上下文。
 * @param event 待处理的输入、传感器或存储事件。
 */
void ControlFsm_HandleEvent(ControlFsm_t *fsm, const AppEvent_t *event)
{
    uint8_t intrusion_detected; /* 本次距离或避障事件是否触发入侵条件。 */

    if ((fsm == NULL) || (event == NULL))
    {
        return;
    }

    fsm->ui_model.updated_at_ms = event->timestamp_ms;

    switch (event->type)
    {
        case APP_EVENT_SENSOR_UPDATED:
            fsm->ui_model.sensor = event->data.sensor;
            ControlFsm_UpdateEnvironmentWarning(fsm);
            if ((fsm->ui_model.armed != 0U) && (ControlFsm_DetectMotion(fsm) != 0U))
            {
                fsm->motion_latched = 1U;
            }
            break;

        case APP_EVENT_DISTANCE_UPDATED:
        case APP_EVENT_OBSTACLE_CHANGED:
            fsm->ui_model.distance = event->data.distance;
            intrusion_detected = event->data.distance.obstacle_detected;
            if ((event->data.distance.valid != 0U) &&
                (event->data.distance.distance_mm <= APP_INTRUSION_DISTANCE_MM))
            {
                intrusion_detected = 1U;
            }
            if ((fsm->ui_model.armed != 0U) && (intrusion_detected != 0U))
            {
                fsm->intrusion_latched = 1U;
            }
            break;

        case APP_EVENT_BUTTON_CHANGED:
            ControlFsm_HandleButton(fsm,
                                    event->data.simple.source,
                                    event->data.simple.value);
            break;

        case APP_EVENT_ENCODER_ROTATED:
            ControlFsm_MovePage(fsm, event->data.simple.value);
            break;

        case APP_EVENT_IR_KEY_RECEIVED:
            ControlFsm_HandleIr(fsm,
                                (uint8_t)event->data.simple.value,
                                event->data.simple.repeat);
            break;

        case APP_EVENT_INPUT_DIAGNOSTICS:
            fsm->ui_model.input_diagnostics = event->data.diagnostics;
            break;

        case APP_EVENT_STORAGE_RESULT:
            fsm->ui_model.storage_ok = event->data.simple.value == APP_STATUS_OK ? 1U : 0U;
            break;

        case APP_EVENT_FAULT:
            if (event->data.simple.source == APP_FAULT_STORAGE)
            {
                fsm->ui_model.storage_ok = 0U;
            }
            else if (event->data.simple.source == APP_FAULT_SHARED_IO)
            {
                fsm->ui_model.distance.valid = 0U;
            }
            break;

        default:
            break;
    }

    ControlFsm_RecalculateState(fsm);
}

/**
 * @brief 根据当前系统状态生成RGB和板载LED灯效命令。
 * @param fsm 当前控制状态机上下文。
 * @param command 用于保存完整灯效命令的指针。
 */
void ControlFsm_BuildIndicator(const ControlFsm_t *fsm, AppIndicatorCmd_t *command)
{
    if ((fsm == NULL) || (command == NULL))
    {
        return;
    }

    command->primary_rgb = 0U;
    command->secondary_rgb = 0U;
    command->pattern = APP_INDICATOR_OFF;
    command->on_time_ms = 0U;
    command->off_time_ms = 0U;

    switch (fsm->ui_model.state)
    {
        case APP_STATE_DISARMED:
            command->primary_rgb = APP_RGB_GREEN;
            command->pattern = APP_INDICATOR_SOLID;
            break;

        case APP_STATE_ARMED:
            command->primary_rgb = APP_RGB_BLUE;
            command->pattern = APP_INDICATOR_SOLID;
            break;

        case APP_STATE_ENV_WARNING:
            command->primary_rgb = APP_RGB_YELLOW;
            command->pattern = APP_INDICATOR_BLINK;
            command->on_time_ms = 500U;
            command->off_time_ms = 500U;
            break;

        case APP_STATE_INTRUSION_ALARM:
            command->primary_rgb = APP_RGB_RED;
            command->secondary_rgb = APP_RGB_BLUE;
            command->pattern = APP_INDICATOR_ALTERNATE;
            command->on_time_ms = 150U;
            command->off_time_ms = 150U;
            break;

        case APP_STATE_MOTION_ALARM:
            command->primary_rgb = APP_RGB_RED;
            command->pattern = APP_INDICATOR_BLINK;
            command->on_time_ms = 150U;
            command->off_time_ms = 150U;
            break;

        case APP_STATE_STORAGE_FAULT:
            command->primary_rgb = APP_RGB_PURPLE;
            command->secondary_rgb = APP_RGB_YELLOW;
            command->pattern = APP_INDICATOR_ALTERNATE;
            command->on_time_ms = 500U;
            command->off_time_ms = 500U;
            break;

        default:
            break;
    }
}

/**
 * @brief 取出并清除状态机中由用户输入产生的存储操作。
 * @param fsm 当前控制状态机上下文。
 * @return 待执行的存储操作，没有请求时返回APP_STORAGE_OP_NONE。
 */
AppStorageOperation_t ControlFsm_TakeStorageOperation(ControlFsm_t *fsm)
{
    AppStorageOperation_t operation; /* 返回给ControlTask的当前待执行存储操作。 */

    if (fsm == NULL)
    {
        return APP_STORAGE_OP_NONE;
    }

    operation = fsm->pending_storage_op;
    fsm->pending_storage_op = APP_STORAGE_OP_NONE;
    return operation;
}

/**
 * @brief 判断给定系统状态是否属于需要立即记录的安防报警。
 * @param state 待检查的系统状态。
 * @return 入侵或移动报警返回1，其他状态返回0。
 */
uint8_t ControlFsm_IsAlarmState(AppSystemState_t state)
{
    return ((state == APP_STATE_INTRUSION_ALARM) ||
            (state == APP_STATE_MOTION_ALARM)) ? 1U : 0U;
}
