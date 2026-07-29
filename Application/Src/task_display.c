#include "app_tasks.h"

#include "app_config.h"
#include "app_resources.h"
#include "driver_lcd.h"
#include "driver_timer.h"
#include "i2c.h"

#define APP_DISPLAY_LINE_COUNT 4U       /* 128×64 OLED使用8×16字体时可显示的文本行数。 */
#define APP_DISPLAY_COLUMN_COUNT 16U    /* OLED每个文本行可显示的字符数。 */
#define APP_DISPLAY_LINE_BUFFER_SIZE 17U /* 每行16个字符加一个字符串结束符。 */
#define APP_DISPLAY_UINT32_DIGITS 10U   /* 32位无符号整数的最大十进制位数。 */

typedef char AppDisplayFrame_t[APP_DISPLAY_LINE_COUNT][APP_DISPLAY_LINE_BUFFER_SIZE]; /* OLED完整4行文本帧类型。 */

/**
 * @brief 把系统状态转换成适合OLED显示的短字符串。
 * @param state 当前系统状态。
 * @return 指向只读状态字符串的指针。
 */
static const char *AppDisplay_StateText(AppSystemState_t state)
{
    switch (state)
    {
        case APP_STATE_DISARMED:
            return "DISARM";

        case APP_STATE_ARMED:
            return "ARMED";

        case APP_STATE_ENV_WARNING:
            return "ENV WARN";

        case APP_STATE_INTRUSION_ALARM:
            return "INTRUSION";

        case APP_STATE_MOTION_ALARM:
            return "MOTION";

        case APP_STATE_STORAGE_FAULT:
            return "FLASH ERR";

        default:
            return "UNKNOWN";
    }
}

/**
 * @brief 把页面编号转换成适合OLED显示的短字符串。
 * @param page 当前OLED页面。
 * @return 指向只读页面名称字符串的指针。
 */
static const char *AppDisplay_PageText(AppUiPage_t page)
{
    switch (page)
    {
        case APP_UI_PAGE_HOME:
            return "SILENT MONITOR";

        case APP_UI_PAGE_SENSOR:
            return "SENSOR DATA";

        case APP_UI_PAGE_SECURITY:
            return "SECURITY";

        case APP_UI_PAGE_SETTINGS:
            return "SETTINGS";

        default:
            return "UNKNOWN";
    }
}

/**
 * @brief 根据Flash在线状态和必选配置生成显示文本。
 * @param storage_ok W25Q64是否已通过设备检测，1表示可用。
 * @return Flash可用、可选缺失或故障对应的只读字符串。
 */
static const char *AppDisplay_StorageText(uint8_t storage_ok)
{
    if (storage_ok != 0U)
    {
        return "FLASH:OK";
    }

    return APP_STORAGE_REQUIRED != 0U ? "FLASH:ERR" : "FLASH:N/A";
}

/**
 * @brief 用空格清空一帧文本，并为每行补上字符串结束符。
 * @param frame 待清空的OLED文本帧。
 */
static void AppDisplay_ClearFrame(AppDisplayFrame_t frame)
{
    uint8_t line_index;   /* 当前处理的文本行索引。 */
    uint8_t column_index; /* 当前处理的字符列索引。 */

    for (line_index = 0U; line_index < APP_DISPLAY_LINE_COUNT; line_index++)
    {
        for (column_index = 0U; column_index < APP_DISPLAY_COLUMN_COUNT; column_index++)
        {
            frame[line_index][column_index] = ' ';
        }

        frame[line_index][APP_DISPLAY_COLUMN_COUNT] = '\0';
    }
}

/**
 * @brief 把字符串写入指定文本行，超出屏幕宽度的部分自动截断。
 * @param line 目标文本行缓冲区。
 * @param x 开始写入的字符列。
 * @param text 待写入的只读字符串。
 */
static void AppDisplay_WriteText(char line[APP_DISPLAY_LINE_BUFFER_SIZE],
                                 uint8_t x,
                                 const char *text)
{
    uint8_t text_index = 0U; /* 当前处理的源字符串索引。 */

    if (text == NULL)
    {
        return;
    }

    while ((x < APP_DISPLAY_COLUMN_COUNT) && (text[text_index] != '\0'))
    {
        line[x] = text[text_index];
        x++;
        text_index++;
    }
}

/**
 * @brief 把32位无符号整数以十进制写入指定文本行。
 * @param line 目标文本行缓冲区。
 * @param x 开始写入的字符列。
 * @param value 待显示的无符号整数。
 * @return 实际写入屏幕范围的字符数。
 */
static uint8_t AppDisplay_WriteUnsigned(char line[APP_DISPLAY_LINE_BUFFER_SIZE],
                                        uint8_t x,
                                        uint32_t value)
{
    char digit_buffer[APP_DISPLAY_UINT32_DIGITS]; /* 按从低位到高位顺序临时保存数字。 */
    uint8_t digit_count = 0U;                   /* 整数转换后包含的十进制位数。 */
    uint8_t written_count = 0U;                 /* 已写入目标文本行的字符数。 */

    do
    {
        digit_buffer[digit_count] = (char)('0' + (value % 10U));
        digit_count++;
        value /= 10U;
    } while ((value > 0U) && (digit_count < APP_DISPLAY_UINT32_DIGITS));

    while ((digit_count > 0U) && ((uint8_t)(x + written_count) < APP_DISPLAY_COLUMN_COUNT))
    {
        digit_count--;
        line[x + written_count] = digit_buffer[digit_count];
        written_count++;
    }

    return written_count;
}

/**
 * @brief 把32位有符号整数以十进制写入指定文本行。
 * @param line 目标文本行缓冲区。
 * @param x 开始写入的字符列。
 * @param value 待显示的有符号整数。
 * @return 实际写入屏幕范围的字符数。
 */
static uint8_t AppDisplay_WriteSigned(char line[APP_DISPLAY_LINE_BUFFER_SIZE],
                                      uint8_t x,
                                      int32_t value)
{
    uint8_t written_count = 0U; /* 包含可选负号在内的实际写入字符数。 */
    uint32_t magnitude;         /* 去除正负号后的数值大小。 */

    if (value < 0)
    {
        AppDisplay_WriteText(line, x, "-");
        x++;
        written_count++;
        magnitude = 0U - (uint32_t)value;
    }
    else
    {
        magnitude = (uint32_t)value;
    }

    written_count = (uint8_t)(written_count + AppDisplay_WriteUnsigned(line, x, magnitude));
    return written_count;
}

/**
 * @brief 以一位小数的形式把放大10倍的定点数写入文本行。
 * @param line 目标文本行缓冲区。
 * @param x 开始写入的字符列。
 * @param value_x10 实际数值的10倍值，例如253表示25.3。
 */
static void AppDisplay_WriteFixed1(char line[APP_DISPLAY_LINE_BUFFER_SIZE],
                                   uint8_t x,
                                   int32_t value_x10)
{
    uint32_t magnitude;     /* 去除正负号后的数值大小。 */
    uint8_t integer_length; /* 整数部分实际写入的字符数。 */

    if (value_x10 < 0)
    {
        AppDisplay_WriteText(line, x, "-");
        x++;
        magnitude = 0U - (uint32_t)value_x10;
    }
    else
    {
        magnitude = (uint32_t)value_x10;
    }

    integer_length = AppDisplay_WriteUnsigned(line, x, magnitude / 10U);
    x = (uint8_t)(x + integer_length);
    AppDisplay_WriteText(line, x, ".");
    x++;

    if (x < APP_DISPLAY_COLUMN_COUNT)
    {
        line[x] = (char)('0' + (magnitude % 10U));
    }
}

/**
 * @brief 在指定文本行生成系统状态。
 * @param model 控制任务生成的最新UI模型。
 * @param line 目标文本行缓冲区。
 */
static void AppDisplay_BuildStateLine(const AppUiModel_t *model,
                                      char line[APP_DISPLAY_LINE_BUFFER_SIZE])
{
    AppDisplay_WriteText(line, 0U, "STATE:");
    AppDisplay_WriteText(line, 6U, AppDisplay_StateText(model->state));
}

/**
 * @brief 在指定文本行生成DHT11温度和湿度。
 * @param model 控制任务生成的最新UI模型。
 * @param line 目标文本行缓冲区。
 */
static void AppDisplay_BuildDhtLine(const AppUiModel_t *model,
                                    char line[APP_DISPLAY_LINE_BUFFER_SIZE])
{
    AppDisplay_WriteText(line, 0U, "T:");
    AppDisplay_WriteText(line, 8U, "H:");

    if ((model->sensor.valid_flags & APP_SENSOR_VALID_DHT11) != 0U)
    {
        AppDisplay_WriteFixed1(line, 2U, model->sensor.temperature_x10);
        line[7] = 'C';
        AppDisplay_WriteFixed1(line, 10U, model->sensor.humidity_x10);
        line[15] = '%';
    }
    else
    {
        AppDisplay_WriteText(line, 2U, "--.-C");
        AppDisplay_WriteText(line, 10U, "--.-%");
    }
}

/**
 * @brief 在指定文本行生成光敏电阻ADC值。
 * @param model 控制任务生成的最新UI模型。
 * @param line 目标文本行缓冲区。
 */
static void AppDisplay_BuildLightLine(const AppUiModel_t *model,
                                      char line[APP_DISPLAY_LINE_BUFFER_SIZE])
{
    AppDisplay_WriteText(line, 0U, "LIGHT:");
    if ((model->sensor.valid_flags & APP_SENSOR_VALID_LIGHT) != 0U)
    {
        (void)AppDisplay_WriteUnsigned(line, 6U, model->sensor.light_raw);
    }
    else
    {
        AppDisplay_WriteText(line, 6U, "----");
    }
}

/**
 * @brief 在指定文本行生成HC-SR04距离。
 * @param model 控制任务生成的最新UI模型。
 * @param line 目标文本行缓冲区。
 */
static void AppDisplay_BuildDistanceLine(const AppUiModel_t *model,
                                         char line[APP_DISPLAY_LINE_BUFFER_SIZE])
{
    uint8_t distance_length; /* 距离数字实际写入的字符数。 */

    AppDisplay_WriteText(line, 0U, "DIST:");
    if (model->distance.valid != 0U)
    {
        distance_length = AppDisplay_WriteUnsigned(line, 5U, model->distance.distance_mm);
        AppDisplay_WriteText(line, (uint8_t)(5U + distance_length), "mm");
    }
    else
    {
        AppDisplay_WriteText(line, 5U, "----mm");
    }
}

/**
 * @brief 在指定文本行生成布防状态和Flash状态。
 * @param model 控制任务生成的最新UI模型。
 * @param line 目标文本行缓冲区。
 */
static void AppDisplay_BuildSystemLine(const AppUiModel_t *model,
                                       char line[APP_DISPLAY_LINE_BUFFER_SIZE])
{
    AppDisplay_WriteText(line, 0U, model->armed != 0U ? "ARM:Y " : "ARM:N ");
    AppDisplay_WriteText(line, 6U, AppDisplay_StorageText(model->storage_ok));
}

/**
 * @brief 在首页最后一行生成DHT11错误码和红外边沿/成功帧计数。
 * @param model 控制任务生成的最新UI模型。
 * @param line 目标文本行缓冲区。
 */
static void AppDisplay_BuildHomeDiagnostics(const AppUiModel_t *model,
                                            char line[APP_DISPLAY_LINE_BUFFER_SIZE])
{
    uint8_t edge_length; /* 红外边沿计数实际写入的字符数。 */

    AppDisplay_WriteText(line, 0U, "DHT:");
    (void)AppDisplay_WriteSigned(line, 4U, model->sensor.dht11_status);
    AppDisplay_WriteText(line, 7U, "IR:");
    edge_length = AppDisplay_WriteUnsigned(line,
                                           10U,
                                           model->input_diagnostics.ir_edge_count);
    AppDisplay_WriteText(line, (uint8_t)(10U + edge_length), "/");
    (void)AppDisplay_WriteUnsigned(line,
                                   (uint8_t)(11U + edge_length),
                                   model->input_diagnostics.ir_frame_ok_count);
}

/**
 * @brief 生成SETTINGS页中的红外中断、解码和DHT11诊断三行信息。
 * @param model 控制任务生成的最新UI模型。
 * @param frame 待写入的OLED完整文本帧。
 */
static void AppDisplay_BuildDiagnosticsPage(const AppUiModel_t *model,
                                            AppDisplayFrame_t frame)
{
    uint8_t edge_length; /* 红外边沿计数实际写入的字符数。 */
    uint8_t ok_length;   /* 红外成功帧计数实际写入的字符数。 */

    AppDisplay_WriteText(frame[1], 0U, "IR EDGE:");
    edge_length = AppDisplay_WriteUnsigned(frame[1],
                                           8U,
                                           model->input_diagnostics.ir_edge_count);
    AppDisplay_WriteText(frame[1], (uint8_t)(8U + edge_length), " L:");
    (void)AppDisplay_WriteUnsigned(frame[1],
                                   (uint8_t)(11U + edge_length),
                                   model->input_diagnostics.ir_pin_level);

    AppDisplay_WriteText(frame[2], 0U, "IR OK:");
    ok_length = AppDisplay_WriteUnsigned(frame[2],
                                         6U,
                                         model->input_diagnostics.ir_frame_ok_count);
    AppDisplay_WriteText(frame[2], (uint8_t)(6U + ok_length), " E:");
    (void)AppDisplay_WriteUnsigned(frame[2],
                                   (uint8_t)(9U + ok_length),
                                   model->input_diagnostics.ir_frame_error_count);

    AppDisplay_WriteText(frame[3], 0U, "DHT STATUS:");
    (void)AppDisplay_WriteSigned(frame[3], 11U, model->sensor.dht11_status);
}

/**
 * @brief 根据完整UI模型生成4行文本，再使用突发传输刷新OLED。
 * @param model 控制任务生成的最新UI模型。
 */
static uint8_t AppDisplay_Render(const AppUiModel_t *model)
{
    AppDisplayFrame_t frame; /* 先在内存中组合好的完整4行OLED文本帧。 */
    uint8_t line_index;      /* 当前发送到OLED的文本行索引。 */

    AppDisplay_ClearFrame(frame);
    AppDisplay_WriteText(frame[0], 0U, AppDisplay_PageText(model->page));

    switch (model->page)
    {
        case APP_UI_PAGE_HOME:
            AppDisplay_BuildStateLine(model, frame[1]);
            AppDisplay_BuildDhtLine(model, frame[2]);
            if ((model->sensor.valid_flags & APP_SENSOR_VALID_DHT11) != 0U)
            {
                AppDisplay_BuildSystemLine(model, frame[3]);
            }
            else
            {
                AppDisplay_BuildHomeDiagnostics(model, frame[3]);
            }
            break;

        case APP_UI_PAGE_SENSOR:
            AppDisplay_BuildDhtLine(model, frame[1]);
            AppDisplay_BuildLightLine(model, frame[2]);
            AppDisplay_BuildDistanceLine(model, frame[3]);
            break;

        case APP_UI_PAGE_SECURITY:
            AppDisplay_BuildStateLine(model, frame[1]);
            AppDisplay_BuildDistanceLine(model, frame[2]);
            AppDisplay_WriteText(frame[3], 0U, model->armed != 0U ? "ARM:Y " : "ARM:N ");
            AppDisplay_WriteText(frame[3],
                                 6U,
                                 model->distance.obstacle_detected != 0U ? "OBSTACLE:Y" : "OBSTACLE:N");
            break;

        case APP_UI_PAGE_SETTINGS:
            AppDisplay_BuildDiagnosticsPage(model, frame);
            break;

        default:
            AppDisplay_BuildStateLine(model, frame[1]);
            AppDisplay_BuildDhtLine(model, frame[2]);
            AppDisplay_BuildSystemLine(model, frame[3]);
            break;
    }

    /* 8×16字体占用两个OLED页，因此四行起始页依次为0、2、4、6。 */
    for (line_index = 0U; line_index < APP_DISPLAY_LINE_COUNT; line_index++)
    {
        if (LCD_PrintLine((uint8_t)(line_index * 2U), frame[line_index]) != 0)
        {
            return 0U;
        }
    }

    return 1U;
}

/**
 * @brief 释放I2C1外设并用9个SCL脉冲尝试解除SDA被从机拉低的状态。
 * @note 调用者必须已经持有g_i2c1Mutex，避免恢复过程中被其他I2C任务打断。
 * @return I2C1重新初始化成功返回1，失败返回0。
 */
static uint8_t AppDisplay_RecoverI2cBus(void)
{
    GPIO_InitTypeDef gpio_config = {0}; /* 临时把PB6和PB7配置成开漏GPIO的参数。 */
    uint8_t clock_pulse_index;          /* 恢复总线时发送的SCL脉冲编号。 */

    (void)HAL_I2C_DeInit(&hi2c1);
    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpio_config.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    gpio_config.Mode = GPIO_MODE_OUTPUT_OD;
    gpio_config.Pull = GPIO_PULLUP;
    gpio_config.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio_config);

    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6 | GPIO_PIN_7, GPIO_PIN_SET);
    udelay(5);

    if (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7) == GPIO_PIN_RESET)
    {
        for (clock_pulse_index = 0U; clock_pulse_index < 9U; clock_pulse_index++)
        {
            HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_RESET);
            udelay(5);
            HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_SET);
            udelay(5);
        }
    }

    /* 手动产生一次STOP条件，然后恢复I2C1复用功能。 */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_RESET);
    udelay(5);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_SET);
    udelay(5);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_SET);
    udelay(5);
    return HAL_I2C_Init(&hi2c1) == HAL_OK ? 1U : 0U;
}

/**
 * @brief 在有限互斥锁等待时间内检查OLED、必要时恢复I2C并刷新一帧。
 * @param model 准备显示的完整UI模型。
 * @param display_initialized OLED是否已经完成初始化的状态指针。
 * @return 刷新成功返回1，设备掉线、互斥锁超时或I2C失败返回0。
 */
static uint8_t AppDisplay_TryRender(const AppUiModel_t *model,
                                    uint8_t *display_initialized)
{
    uint8_t render_ok = 0U;    /* 本次OLED初始化和刷新是否全部成功。 */
    uint8_t device_ready = 0U; /* OLED是否已在I2C1总线上正常应答。 */

    if ((model == NULL) || (display_initialized == NULL))
    {
        return 0U;
    }

    if (xSemaphoreTake(g_i2c1Mutex,
                       pdMS_TO_TICKS(APP_I2C_MUTEX_TIMEOUT_MS)) != pdTRUE)
    {
        *display_initialized = 0U;
        return 0U;
    }

    device_ready = LCD_IsReady() != 0 ? 1U : 0U;
    if (device_ready == 0U)
    {
        if (AppDisplay_RecoverI2cBus() != 0U)
        {
            device_ready = LCD_IsReady() != 0 ? 1U : 0U;
        }
    }

    if (device_ready != 0U)
    {
        if (*display_initialized == 0U)
        {
            LCD_Init();
        }

        render_ok = AppDisplay_Render(model);
    }

    if (render_ok != 0U)
    {
        *display_initialized = 1U;
    }
    else
    {
        *display_initialized = 0U;
        (void)AppDisplay_RecoverI2cBus();
    }

    xSemaphoreGive(g_i2c1Mutex);
    return render_ok;
}

/**
 * @brief 显示任务入口，接收完整UI快照并独占OLED接口。
 * @param argument FreeRTOS传入的任务参数，当前未使用。
 */
void AppDisplayTask(void *argument)
{
    AppUiModel_t model = {0};           /* 准备显示的最新完整UI模型。 */
    AppUiModel_t pending_model = {0};   /* 限速等待期间队列中到达的更新UI模型。 */
    TickType_t last_render_time = 0U;   /* 上一次完成OLED刷新的系统节拍。 */
    TickType_t current_time;            /* 准备刷新时读取的当前系统节拍。 */
    TickType_t elapsed_time;            /* 距离上一次刷新的已用节拍数。 */
    BaseType_t receive_result;          /* 本次等待UI模型的FreeRTOS队列返回值。 */
    uint8_t display_initialized = 0U;   /* OLED是否已经通过在线检查并完成初始化。 */
    const TickType_t minimum_period =   /* OLED两次刷新之间的最小节拍间隔。 */
        pdMS_TO_TICKS(APP_DISPLAY_MIN_PERIOD_MS);
    const TickType_t retry_period =     /* OLED掉线后的重新检测节拍间隔。 */
        pdMS_TO_TICKS(APP_DISPLAY_RETRY_PERIOD_MS);

    /* 显式标记任务参数暂未使用，避免编译器产生警告。 */
    (void)argument;

    /* 如果启动队列中还没有数据，使用安全的默认撤防页面。 */
    model.state = APP_STATE_DISARMED;
    model.page = APP_UI_PAGE_HOME;
    model.storage_ok = 0U;
    (void)xQueueReceive(g_uiQueue, &model, 0U);

    /* 首次尝试初始化和刷新；失败后由主循环定期恢复，不阻塞其他任务。 */
    if (AppDisplay_TryRender(&model, &display_initialized) != 0U)
    {
        last_render_time = xTaskGetTickCount();
    }

    for (;;)
    {
        /* OLED在线时等待新模型；掉线时按固定周期唤醒并尝试恢复。 */
        receive_result = xQueueReceive(g_uiQueue,
                                       &pending_model,
                                       display_initialized != 0U ?
                                       portMAX_DELAY : retry_period);
        if (receive_result == pdPASS)
        {
            model = pending_model;

            /* 必要时短暂延时，使OLED刷新频率不超过每秒20次。 */
            current_time = xTaskGetTickCount();
            elapsed_time = current_time - last_render_time;
            if ((display_initialized != 0U) && (elapsed_time < minimum_period))
            {
                vTaskDelay(minimum_period - elapsed_time);
            }

            /* 延时期间如果到达了新模型，只保留最新一份，避免显示旧帧。 */
            while (xQueueReceive(g_uiQueue, &pending_model, 0U) == pdPASS)
            {
                model = pending_model;
            }
        }

        if ((receive_result == pdPASS) || (display_initialized == 0U))
        {
            if (AppDisplay_TryRender(&model, &display_initialized) != 0U)
            {
                last_render_time = xTaskGetTickCount();
            }
        }
    }
}
