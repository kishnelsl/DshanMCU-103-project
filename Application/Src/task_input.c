#include "app_tasks.h"

#include "app_config.h"
#include "app_resources.h"
#include "driver_ir_receiver.h"
#include "driver_key.h"
#include "driver_rotary_encoder.h"

/* 按键消抖和长按判定所需的独立状态。 */
typedef struct
{
    uint8_t candidate_state;    /* 当前正在消抖确认的原始电平状态。 */
    uint8_t stable_state;       /* 已通过消抖确认的稳定按键状态。 */
    uint8_t long_press_sent;    /* 本次按下是否已发送过长按事件。 */
    uint8_t reserved;           /* 保留字节，用于结构体对齐。 */
    TickType_t candidate_since; /* 候选状态开始保持稳定的系统节拍。 */
    TickType_t pressed_since;   /* 本次稳定按下开始的系统节拍。 */
} AppInputButtonState_t;

/**
 * @brief 把FreeRTOS节拍转换成应用事件使用的毫秒时间戳。
 * @param tick 待转换的FreeRTOS系统节拍。
 * @return 对应的32位毫秒时间戳。
 */
static uint32_t AppInput_TickToMs(TickType_t tick)
{
    return (uint32_t)(tick * portTICK_PERIOD_MS);
}

/**
 * @brief 向控制任务发送一个已经消抖的按键事件。
 * @param source 产生事件的输入设备。
 * @param action 按下、释放或长按动作。
 * @param now 事件产生时的FreeRTOS系统节拍。
 */
static void AppInput_PublishButton(AppInputSource_t source,
                                   AppButtonAction_t action,
                                   TickType_t now)
{
    AppEvent_t event = {0}; /* 待发送到应用事件队列的按键事件。 */

    event.type = APP_EVENT_BUTTON_CHANGED;
    event.timestamp_ms = AppInput_TickToMs(now);
    event.data.button.source = source;
    event.data.button.action = action;
    (void)xQueueSendToBack(g_appEventQueue, &event, 0U);
}

/**
 * @brief 向控制任务发送EC11旋转事件。
 * @param steps 旋转格数，正数表示右转，负数表示左转。
 * @param now 事件产生时的FreeRTOS系统节拍。
 */
static void AppInput_PublishEncoder(int8_t steps, TickType_t now)
{
    AppEvent_t event = {0}; /* 待发送到应用事件队列的旋转事件。 */

    event.type = APP_EVENT_ENCODER_ROTATED;
    event.timestamp_ms = AppInput_TickToMs(now);
    event.data.encoder.steps = steps;
    (void)xQueueSendToBack(g_appEventQueue, &event, 0U);
}

/**
 * @brief 向控制任务发送一个红外遥控器按键事件。
 * @param device NEC协议中的设备地址。
 * @param command NEC协议中的按键命令码。
 * @param is_repeat 是否由长按重复帧产生，1表示是。
 * @param now 事件产生时的FreeRTOS系统节拍。
 */
static void AppInput_PublishIr(uint8_t device,
                               uint8_t command,
                               uint8_t is_repeat,
                               TickType_t now)
{
    AppEvent_t event = {0}; /* 待发送到应用事件队列的红外按键事件。 */

    event.type = APP_EVENT_IR_KEY_RECEIVED;
    event.timestamp_ms = AppInput_TickToMs(now);
    event.data.ir.device = device;
    event.data.ir.command = command;
    event.data.ir.is_repeat = is_repeat;
    (void)xQueueSendToBack(g_appEventQueue, &event, 0U);
}

/**
 * @brief 读取并发布红外接收器中断与解码诊断快照。
 * @param now 诊断快照产生时的FreeRTOS系统节拍。
 */
static void AppInput_PublishDiagnostics(TickType_t now)
{
    IRReceiver_Diagnostics_t driver_diagnostics = {0}; /* 从红外驱动读取的底层诊断快照。 */
    AppEvent_t event = {0};                            /* 发送给控制任务的输入诊断事件。 */

    IRReceiver_GetDiagnostics(&driver_diagnostics);

    event.type = APP_EVENT_INPUT_DIAGNOSTICS;
    event.timestamp_ms = AppInput_TickToMs(now);
    event.data.input_diagnostics.ir_edge_count = driver_diagnostics.edge_count;
    event.data.input_diagnostics.ir_frame_ok_count = driver_diagnostics.frame_ok_count;
    event.data.input_diagnostics.ir_frame_error_count = driver_diagnostics.frame_error_count;
    event.data.input_diagnostics.last_ir_device = driver_diagnostics.last_device;
    event.data.input_diagnostics.last_ir_command = driver_diagnostics.last_command;
    event.data.input_diagnostics.ir_pin_level = driver_diagnostics.pin_level;
    event.data.input_diagnostics.reserved = 0U;
    (void)xQueueSendToBack(g_appEventQueue, &event, 0U);
}

/**
 * @brief 使用当前原始电平初始化一组按键消抖状态。
 * @param state 待初始化的按键状态。
 * @param raw_pressed 当前原始按键状态，1表示按下。
 * @param now 初始化时的FreeRTOS系统节拍。
 */
static void AppInput_InitButtonState(AppInputButtonState_t *state,
                                     uint8_t raw_pressed,
                                     TickType_t now)
{
    state->candidate_state = raw_pressed;
    state->stable_state = raw_pressed;
    state->long_press_sent = 0U;
    state->reserved = 0U;
    state->candidate_since = now;
    state->pressed_since = now;
}

/**
 * @brief 对一路按键执行非阻塞消抖、边沿检测和长按判定。
 * @param state 该按键持续保存的消抖状态。
 * @param source 产生事件的输入设备。
 * @param raw_pressed 本次轮询读到的原始状态，1表示按下。
 * @param now 本次轮询的FreeRTOS系统节拍。
 */
static void AppInput_UpdateButton(AppInputButtonState_t *state,
                                  AppInputSource_t source,
                                  uint8_t raw_pressed,
                                  TickType_t now)
{
    const TickType_t debounce_ticks = pdMS_TO_TICKS(APP_INPUT_DEBOUNCE_MS);     /* 按键状态需要稳定的消抖节拍数。 */
    const TickType_t long_press_ticks = pdMS_TO_TICKS(APP_INPUT_LONG_PRESS_MS); /* 判定为长按所需的节拍数。 */

    if (raw_pressed != state->candidate_state)
    {
        state->candidate_state = raw_pressed;
        state->candidate_since = now;
    }

    if ((state->candidate_state != state->stable_state) &&
        ((now - state->candidate_since) >= debounce_ticks))
    {
        state->stable_state = state->candidate_state;

        if (state->stable_state != 0U)
        {
            state->pressed_since = now;
            state->long_press_sent = 0U;
            AppInput_PublishButton(source, APP_BUTTON_PRESSED, now);
        }
        else
        {
            AppInput_PublishButton(source, APP_BUTTON_RELEASED, now);
        }
    }

    if ((state->stable_state != 0U) &&
        (state->long_press_sent == 0U) &&
        ((now - state->pressed_since) >= long_press_ticks))
    {
        state->long_press_sent = 1U;
        AppInput_PublishButton(source, APP_BUTTON_LONG_PRESSED, now);
    }
}

/**
 * @brief 输入任务入口，周期读取K1、EC11和红外接收器。
 * @param argument FreeRTOS传入的任务参数，当前未使用。
 */
void AppInputTask(void *argument)
{
    AppInputButtonState_t k1_state;      /* K1按键的消抖和长按状态。 */
    AppInputButtonState_t encoder_state; /* EC11按压开关的消抖和长按状态。 */
    TickType_t last_wake_time;           /* 上一次周期唤醒的系统节拍值。 */
    TickType_t current_time;             /* 本轮输入采样的当前系统节拍。 */
    TickType_t last_diagnostic_time;     /* 上一次发布红外诊断快照的系统节拍。 */
    int32_t encoder_count;               /* EC11驱动累计的旋转计数。 */
    int32_t previous_encoder_count;      /* 上一轮已处理的EC11累计计数。 */
    int32_t encoder_speed;               /* EC11驱动返回的旋转速度，当前仅用于完整读取接口。 */
    int32_t encoder_key;                 /* EC11按压开关原始状态，1表示按下。 */
    int32_t encoder_delta;               /* 本轮与上轮之间的EC11旋转格数。 */
    uint8_t ir_device;                   /* 本次从红外环形缓冲区读取的设备地址。 */
    uint8_t ir_command;                  /* 本次从红外环形缓冲区读取的按键命令码。 */
    uint8_t last_ir_device = 0U;         /* 最近一个非重复红外帧的设备地址。 */
    uint8_t last_ir_command = 0U;        /* 最近一个非重复红外帧的按键命令码。 */
    uint8_t has_last_ir = 0U;            /* 是否已经收到可供重复帧复用的红外按键。 */
    TickType_t last_ir_pressed_time = 0U; /* 最近一个非重复红外帧产生时的系统节拍。 */

    /* 显式标记任务参数暂未使用，避免编译器产生警告。 */
    (void)argument;

    
    Key_Init();
    RotaryEncoder_Init();
    IRReceiver_Init();

    current_time = xTaskGetTickCount();
    RotaryEncoder_Read(&encoder_count, &encoder_speed, &encoder_key);
    previous_encoder_count = encoder_count;
    AppInput_InitButtonState(&k1_state, Key_Read() != 0 ? 1U : 0U, current_time);
    AppInput_InitButtonState(&encoder_state, encoder_key != 0 ? 1U : 0U, current_time);
    last_wake_time = current_time;
    last_diagnostic_time = current_time;
    AppInput_PublishDiagnostics(current_time);

    for (;;)
    {
        current_time = xTaskGetTickCount();
        RotaryEncoder_Read(&encoder_count, &encoder_speed, &encoder_key);

        AppInput_UpdateButton(&k1_state,
                              APP_INPUT_K1,
                              Key_Read() != 0 ? 1U : 0U,
                              current_time);
        AppInput_UpdateButton(&encoder_state,
                              APP_INPUT_ENCODER_BUTTON,
                              encoder_key != 0 ? 1U : 0U,
                              current_time);

        encoder_delta = encoder_count - previous_encoder_count;
        previous_encoder_count = encoder_count;
        if (encoder_delta > 127)
        {
            encoder_delta = 127;
        }
        else if (encoder_delta < -127)
        {
            encoder_delta = -127;
        }

        if (encoder_delta != 0)
        {
            AppInput_PublishEncoder((int8_t)encoder_delta, current_time);
        }

        /* 一次取完驱动环形缓冲区中的所有完整红外按键。 */
        while (IRReceiver_Read(&ir_device, &ir_command) == 0)
        {
            if ((ir_device == 0U) && (ir_command == 0U))
            {
                if ((has_last_ir != 0U) &&
                    ((current_time - last_ir_pressed_time) >=
                     pdMS_TO_TICKS(APP_IR_REPEAT_LONG_PRESS_MS)))
                {
                    AppInput_PublishIr(last_ir_device, last_ir_command, 1U, current_time);
                }
            }
            else
            {
                last_ir_device = ir_device;
                last_ir_command = ir_command;
                has_last_ir = 1U;
                last_ir_pressed_time = current_time;
                AppInput_PublishIr(ir_device, ir_command, 0U, current_time);
            }
        }

        /* 周期发布底层计数，按键无响应时可直接从OLED判断中断或解码停在哪层。 */
        if ((current_time - last_diagnostic_time) >=
            pdMS_TO_TICKS(APP_INPUT_DIAGNOSTIC_PERIOD_MS))
        {
            AppInput_PublishDiagnostics(current_time);
            last_diagnostic_time = current_time;
        }

        vTaskDelayUntil(&last_wake_time, pdMS_TO_TICKS(APP_INPUT_POLL_PERIOD_MS));
    }
}
