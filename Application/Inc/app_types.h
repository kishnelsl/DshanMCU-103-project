#ifndef APP_TYPES_H
#define APP_TYPES_H

#include <stdint.h>

/* 应用层函数统一使用的返回状态。 */
typedef enum
{
    APP_STATUS_OK = 0,             /* 操作成功。 */
    APP_STATUS_ERROR,              /* 普通错误。 */
    APP_STATUS_NO_MEMORY,          /* FreeRTOS堆内存不足。 */
    APP_STATUS_INVALID_ARGUMENT    /* 函数参数无效。 */
} AppStatus_t;

/* 发送到ControlTask的消息类别。 */
typedef enum
{
    APP_EVENT_SENSOR_UPDATED = 0,  /* 温湿度、光照或姿态数据更新。 */
    APP_EVENT_DISTANCE_UPDATED,    /* 超声波距离更新。 */
    APP_EVENT_OBSTACLE_CHANGED,    /* 红外避障状态改变。 */
    APP_EVENT_BUTTON_CHANGED,      /* K1或EC11按键动作。 */
    APP_EVENT_ENCODER_ROTATED,     /* EC11旋转。 */
    APP_EVENT_IR_KEY_RECEIVED,     /* 收到红外遥控器按键。 */
    APP_EVENT_INPUT_DIAGNOSTICS,   /* 红外接收诊断数据更新。 */
    APP_EVENT_STORAGE_RESULT,      /* Flash操作完成。 */
    APP_EVENT_FAULT                /* 设备故障。 */
} AppEventType_t;

/* 系统当前工作状态，只允许ControlTask修改。 */
typedef enum
{
    APP_STATE_DISARMED = 0,        /* 撤防。 */
    APP_STATE_ARMED,               /* 已布防，尚未报警。 */
    APP_STATE_ENV_WARNING,         /* 温湿度或光照越界。 */
    APP_STATE_INTRUSION_ALARM,     /* 距离或避障触发入侵。 */
    APP_STATE_MOTION_ALARM,        /* 姿态传感器检测到移动。 */
    APP_STATE_STORAGE_FAULT        /* Flash读写失败。 */
} AppSystemState_t;

/* OLED页面编号。 */
typedef enum
{
    APP_UI_PAGE_HOME = 0,          /* 首页。 */
    APP_UI_PAGE_SENSOR,            /* 传感器页。 */
    APP_UI_PAGE_SECURITY,          /* 安防页。 */
    APP_UI_PAGE_SETTINGS           /* 诊断页。 */
} AppUiPage_t;

/* W25Q64需要执行的操作。 */
typedef enum
{
    APP_STORAGE_OP_NONE = 0,       /* 不执行操作。 */
    APP_STORAGE_OP_WRITE_PERIODIC, /* 写周期记录。 */
    APP_STORAGE_OP_WRITE_ALARM,    /* 写报警记录。 */
    APP_STORAGE_OP_READ_LATEST,    /* 读取最近记录。 */
    APP_STORAGE_OP_ERASE_LOG       /* 擦除记录区。 */
} AppStorageOperation_t;

/* RGB与板载LED的显示方式。 */
typedef enum
{
    APP_INDICATOR_OFF = 0,         /* 熄灭。 */
    APP_INDICATOR_SOLID,           /* 常亮。 */
    APP_INDICATOR_BLINK,           /* 单色闪烁。 */
    APP_INDICATOR_ALTERNATE        /* 两色交替。 */
} AppIndicatorPattern_t;

/* 传感器数据有效位。 */
#define APP_SENSOR_VALID_DHT11    (1U << 0) /* 温湿度有效。 */
#define APP_SENSOR_VALID_LIGHT    (1U << 1) /* 光照有效。 */
#define APP_SENSOR_VALID_MPU6050  (1U << 2) /* 姿态有效。 */

/* APP_EVENT_BUTTON_CHANGED使用的输入来源和动作值。 */
#define APP_INPUT_K1              0U /* 独立按键K1。 */
#define APP_INPUT_ENCODER_BUTTON  1U /* EC11按压开关。 */
#define APP_BUTTON_RELEASED       0U /* 按键释放。 */
#define APP_BUTTON_PRESSED        1U /* 短按。 */
#define APP_BUTTON_LONG_PRESSED   2U /* 长按。 */

/* APP_EVENT_FAULT使用的故障来源。 */
#define APP_FAULT_SENSOR           1U /* DHT11、光敏或MPU6050故障。 */
#define APP_FAULT_SHARED_IO        2U /* HC-SR04或共享引脚故障。 */
#define APP_FAULT_STORAGE          3U /* W25Q64故障。 */

/* 温湿度、光照和姿态的一次采样快照；定点数避免浮点运算。 */
typedef struct
{
    int16_t temperature_x10;   /* 温度的10倍值，例如253表示25.3摄氏度。 */
    uint16_t humidity_x10;     /* 湿度的10倍值，例如658表示65.8%。 */
    uint16_t light_raw;        /* 光敏ADC原始值。 */
    int16_t accel_mg[3];       /* 三轴加速度，单位mg。 */
    int16_t gyro_dps[3];       /* 三轴角速度，单位度每秒。 */
    uint8_t valid_flags;       /* 上面三个APP_SENSOR_VALID_*的组合。 */
    int8_t dht11_status;       /* DHT11最近一次读取结果。 */
} AppSensorData_t;

/* HC-SR04距离和红外避障状态。 */
typedef struct
{
    uint16_t distance_mm;      /* 超声波距离，单位毫米。 */
    uint8_t valid;             /* 距离是否有效。 */
    uint8_t obstacle_detected; /* 是否检测到障碍物。 */
} AppDistanceData_t;

/* 红外接收链路诊断数据。 */
typedef struct
{
    uint32_t ir_edge_count;        /* PB10边沿中断次数。 */
    uint32_t ir_frame_ok_count;    /* NEC解码成功帧数。 */
    uint32_t ir_frame_error_count; /* NEC解码失败帧数。 */
    uint8_t last_ir_device;        /* 最近成功帧设备地址。 */
    uint8_t last_ir_command;       /* 最近成功帧按键码。 */
    uint8_t ir_pin_level;          /* PB10当前电平。 */
    uint8_t reserved;              /* 对齐保留字节。 */
} AppInputDiagnostics_t;

/*
 * 任务之间传递的统一事件。
 *
 * data成员只按type解释：
 * - SENSOR_UPDATED使用sensor；DISTANCE_UPDATED和OBSTACLE_CHANGED使用distance；
 * - INPUT_DIAGNOSTICS使用diagnostics；其余短消息使用simple。
 * - simple.value依次表示：按键动作、旋钮步数、红外按键码、Flash结果或故障码。
 * - simple.source依次表示：按键来源、红外设备地址、Flash操作类型或故障来源。
 * - simple.repeat仅用于红外重复帧。
 */
typedef struct
{
    AppEventType_t type;       /* 当前消息类别。 */
    uint32_t timestamp_ms;     /* 消息产生时的毫秒时间。 */
    union
    {
        AppSensorData_t sensor;             /* 传感器消息。 */
        AppDistanceData_t distance;          /* 距离和避障消息。 */
        AppInputDiagnostics_t diagnostics;   /* 红外诊断消息。 */
        struct
        {
            int32_t value;   /* 简单消息的主数值。 */
            uint8_t source;  /* 简单消息的来源或子类型。 */
            uint8_t repeat;  /* 红外重复帧标志。 */
        } simple;
    } data;
} AppEvent_t;

/* 发送给OLED的完整显示快照。 */
typedef struct
{
    uint32_t updated_at_ms;             /* 快照生成时间，也用于日志时间。 */
    AppSystemState_t state;             /* 当前系统状态。 */
    AppSensorData_t sensor;             /* 最新传感器数据。 */
    AppDistanceData_t distance;         /* 最新距离和避障数据。 */
    AppInputDiagnostics_t input_diagnostics; /* 红外诊断数据。 */
    AppUiPage_t page;                   /* 当前OLED页。 */
    uint8_t armed;                      /* 是否已布防。 */
    uint8_t storage_ok;                 /* Flash是否正常。 */
} AppUiModel_t;

/* 控制任务发送给指示灯任务的灯效参数。 */
typedef struct
{
    uint32_t primary_rgb;       /* 主颜色，格式0x00RRGGBB。 */
    uint32_t secondary_rgb;     /* 交替时使用的第二种颜色。 */
    AppIndicatorPattern_t pattern; /* 显示方式。 */
    uint16_t on_time_ms;        /* 主颜色保持时间。 */
    uint16_t off_time_ms;       /* 熄灭或第二颜色保持时间。 */
} AppIndicatorCmd_t;

/* 写入Flash的一条环境或报警记录。 */
typedef struct
{
    uint32_t timestamp_ms;      /* 日志时间。 */
    AppSystemState_t state;     /* 生成日志时的状态。 */
    AppSensorData_t sensor;     /* 传感器快照。 */
    AppDistanceData_t distance; /* 距离快照。 */
} AppLogRecord_t;

/* 控制任务发送给SharedIoTask的Flash请求。 */
typedef struct
{
    AppStorageOperation_t operation; /* 要执行的Flash操作。 */
    uint32_t request_id;              /* 日志序号。 */
    AppLogRecord_t record;            /* 写操作要保存的内容。 */
} AppStorageReq_t;

#endif /* APP_TYPES_H */
