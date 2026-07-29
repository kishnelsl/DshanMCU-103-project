#include "app_tasks.h"

#include "app_config.h"
#include "app_resources.h"
#include "driver_color_led.h"
#include "driver_led.h"

/**
 * @brief 同时设置RGB颜色，并让板载LED跟随当前阶段的亮灭状态。
 * @param rgb 24位RGB颜色，格式为0x00RRGGBB；0表示熄灭。
 */
static void AppIndicator_ApplyColor(uint32_t rgb)
{
    uint32_t safe_rgb = rgb & 0x00FFFFFFUL; /* 去掉颜色值最高字节中的无效数据。 */

    ColorLED_Set(safe_rgb);
    Led_Control(LED_GREEN, safe_rgb != 0U ? 1 : 0);
}

/**
 * @brief 把灯效阶段时长从毫秒转换成至少一个系统节拍。
 * @param duration_ms 命令指定的阶段时长，0表示使用默认时长。
 * @return 可直接传给xQueueReceive的等待节拍数。
 */
static TickType_t AppIndicator_DurationToTicks(uint16_t duration_ms)
{
    uint32_t effective_ms; /* 处理默认值之后的实际毫秒数。 */
    TickType_t duration_ticks; /* 毫秒数转换得到的FreeRTOS节拍数。 */

    effective_ms = duration_ms == 0U ? APP_INDICATOR_DEFAULT_PHASE_MS : duration_ms;
    duration_ticks = pdMS_TO_TICKS(effective_ms);

    /* 低节拍率配置下也至少等待一个节拍，避免任务无延时循环。 */
    return duration_ticks == 0U ? 1U : duration_ticks;
}

/**
 * @brief 指示灯任务入口，接收灯效命令并独占RGB灯与板载LED接口。
 * @param argument FreeRTOS传入的任务参数，当前未使用。
 */
void AppIndicatorTask(void *argument)
{
    AppIndicatorCmd_t command = {0};     /* 当前正在执行的完整灯效命令。 */
    BaseType_t receive_result;           /* 本次接收灯效命令的FreeRTOS返回值。 */
    TickType_t wait_ticks = portMAX_DELAY; /* 距离下一次灯效切换需要等待的节拍。 */
    uint8_t primary_phase = 1U;          /* 1表示当前处于点亮或主颜色阶段。 */

    /* 显式标记任务参数暂未使用，避免编译器产生警告。 */
    (void)argument;

    /* 初始化RGB PWM与板载LED，并确保启动时所有灯都熄灭。 */
    ColorLED_Init();
    Led_Init();
    AppIndicator_ApplyColor(0U);

    for (;;)
    {
        /* 静态灯效永久等待新命令，动态灯效等待到当前阶段结束。 */
        receive_result = xQueueReceive(g_indicatorQueue, &command, wait_ticks);

        if (receive_result == pdPASS)
        {
            /* 新命令总是从主颜色阶段开始执行。 */
            primary_phase = 1U;

            switch (command.pattern)
            {
                case APP_INDICATOR_OFF:
                    AppIndicator_ApplyColor(0U);
                    wait_ticks = portMAX_DELAY;
                    break;

                case APP_INDICATOR_SOLID:
                    AppIndicator_ApplyColor(command.primary_rgb);
                    wait_ticks = portMAX_DELAY;
                    break;

                case APP_INDICATOR_BLINK:
                    AppIndicator_ApplyColor(command.primary_rgb);
                    wait_ticks = AppIndicator_DurationToTicks(command.on_time_ms);
                    break;

                case APP_INDICATOR_ALTERNATE:
                    AppIndicator_ApplyColor(command.primary_rgb);
                    wait_ticks = AppIndicator_DurationToTicks(command.on_time_ms);
                    break;

                default:
                    AppIndicator_ApplyColor(0U);
                    wait_ticks = portMAX_DELAY;
                    break;
            }

            continue;
        }

        /* 等待超时说明动态灯效的当前阶段已经结束，需要切换阶段。 */
        if (command.pattern == APP_INDICATOR_BLINK)
        {
            primary_phase = primary_phase == 0U ? 1U : 0U;
            if (primary_phase != 0U)
            {
                AppIndicator_ApplyColor(command.primary_rgb);
                wait_ticks = AppIndicator_DurationToTicks(command.on_time_ms);
            }
            else
            {
                AppIndicator_ApplyColor(0U);
                wait_ticks = AppIndicator_DurationToTicks(command.off_time_ms);
            }
        }
        else if (command.pattern == APP_INDICATOR_ALTERNATE)
        {
            primary_phase = primary_phase == 0U ? 1U : 0U;
            if (primary_phase != 0U)
            {
                AppIndicator_ApplyColor(command.primary_rgb);
                wait_ticks = AppIndicator_DurationToTicks(command.on_time_ms);
            }
            else
            {
                AppIndicator_ApplyColor(command.secondary_rgb);
                wait_ticks = AppIndicator_DurationToTicks(command.off_time_ms);
            }
        }
    }
}
