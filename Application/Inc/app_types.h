#ifndef APP_TYPES_H
#define APP_TYPES_H

#include <stdint.h>

/* 应用层函数统一使用的返回状态。 */
typedef enum
{
    APP_STATUS_OK = 0,             /* 操作成功。 */
    APP_STATUS_ERROR,              /* 未进一步分类的普通错误。 */
    APP_STATUS_NO_MEMORY,          /* FreeRTOS堆内存不足。 */
    APP_STATUS_INVALID_ARGUMENT    /* 函数参数无效。 */
} AppStatus_t;

/* 应用事件类型；所有输入变化和采样结果最终都发送给控制任务。 */
typedef enum
{
    APP_EVENT_NONE = 0,            /* 空事件，不携带有效业务含义。 */
    APP_EVENT_SENSOR_UPDATED,      /* DHT11、光敏或MPU6050数据已更新。 */
    APP_EVENT_DISTANCE_UPDATED,    /* HC-SR04距离数据已更新。 */
    APP_EVENT_OBSTACLE_CHANGED,    /* 红外避障模块的检测状态发生变化。 */
    APP_EVENT_BUTTON_CHANGED,      /* K1或EC11按键状态发生变化。 */
    APP_EVENT_ENCODER_ROTATED,     /* EC11旋钮发生转动。 */
    APP_EVENT_IR_KEY_RECEIVED,     /* 收到红外遥控器按键。 */
    APP_EVENT_INPUT_DIAGNOSTICS,   /* 红外输入链路诊断计数已经更新。 */
    APP_EVENT_STORAGE_RESULT,      /* W25Q64存储请求已经完成。 */
    APP_EVENT_FAULT                /* 传感器、共享IO或存储模块发生故障。 */
} AppEventType_t;

/* 系统当前工作状态，由控制任务唯一修改。 */
typedef enum
{
    APP_STATE_DISARMED = 0,        /* 撤防状态。 */
    APP_STATE_ARMED,               /* 已布防且没有报警。 */
    APP_STATE_ENV_WARNING,         /* 温湿度或光照越过环境阈值。 */
    APP_STATE_INTRUSION_ALARM,     /* 距离或避障传感器触发入侵报警。 */
    APP_STATE_MOTION_ALARM,        /* MPU6050检测到移动或碰撞。 */
    APP_STATE_STORAGE_FAULT        /* W25Q64读写或擦除失败。 */
} AppSystemState_t;

/* 产生按键事件的输入设备。 */
typedef enum
{
    APP_INPUT_K1 = 0,              /* 独立按键K1。 */
    APP_INPUT_ENCODER_BUTTON,      /* EC11旋钮自带的按压开关。 */
    APP_INPUT_IR_REMOTE            /* 红外遥控器按键。 */
} AppInputSource_t;

/* 按键动作类型。 */
typedef enum
{
    APP_BUTTON_RELEASED = 0,       /* 按键释放。 */
    APP_BUTTON_PRESSED,            /* 按键短按。 */
    APP_BUTTON_LONG_PRESSED        /* 按键长按。 */
} AppButtonAction_t;

/* 传感器数据有效位，可通过按位或同时表示多组有效数据。 */
typedef enum
{
    APP_SENSOR_VALID_DHT11 = (1U << 0),   /* 温湿度数据有效。 */
    APP_SENSOR_VALID_LIGHT = (1U << 1),   /* 光照ADC数据有效。 */
    APP_SENSOR_VALID_MPU6050 = (1U << 2)  /* 加速度和角速度数据有效。 */
} AppSensorValidFlag_t;

/* 传感器快照；采用定点数，避免Cortex-M3进行不必要的浮点运算。 */
typedef struct
{
    int16_t temperature_x10;   /* 温度的10倍值，例如253表示25.3摄氏度。 */
    uint16_t humidity_x10;     /* 相对湿度的10倍值，例如658表示65.8%。 */
    uint16_t light_raw;        /* 光敏电阻采集到的原始ADC数值。 */
    int16_t accel_mg[3];       /* X、Y、Z三轴加速度，单位为mg。 */
    int16_t gyro_dps[3];       /* X、Y、Z三轴角速度，单位为度每秒。 */
    uint8_t valid_flags;       /* AppSensorValidFlag_t组成的数据有效位掩码。 */
    int8_t dht11_status;       /* 最近一次DHT11读取状态，0成功、正数等待、负数失败。 */
} AppSensorData_t;

/* HC-SR04距离和红外避障状态。 */
typedef struct
{
    uint16_t distance_mm;      /* HC-SR04测得的距离，单位为毫米。 */
    uint8_t valid;             /* 距离值是否有效，1表示有效，0表示无效。 */
    uint8_t obstacle_detected; /* 是否检测到障碍物，1表示检测到。 */
} AppDistanceData_t;

/* 普通按键事件载荷。 */
typedef struct
{
    AppInputSource_t source;   /* 本次事件来自哪个输入设备。 */
    AppButtonAction_t action;  /* 本次按键的动作类型。 */
} AppButtonEvent_t;

/* EC11旋转事件载荷。 */
typedef struct
{
    int8_t steps;              /* 旋转格数；负数表示左转，正数表示右转。 */
    uint8_t reserved[3];       /* 保留字节，用于结构体对齐。 */
} AppEncoderEvent_t;

/* 红外遥控器按键事件载荷。 */
typedef struct
{
    uint8_t device;            /* 红外协议中的设备地址。 */
    uint8_t command;           /* 红外协议中的按键命令码。 */
    uint8_t is_repeat;         /* 是否为长按产生的重复帧，1表示是。 */
    uint8_t reserved;          /* 保留字节，用于结构体对齐。 */
} AppIrEvent_t;

/* InputTask周期发布的红外接收链路诊断数据。 */
typedef struct
{
    uint32_t ir_edge_count;       /* PB10检测到的红外双边沿中断累计次数。 */
    uint32_t ir_frame_ok_count;   /* 成功通过NEC校验的帧累计次数。 */
    uint32_t ir_frame_error_count;/* NEC前导码、脉宽或反码校验失败的帧累计次数。 */
    uint8_t last_ir_device;       /* 最近有效红外帧的设备地址。 */
    uint8_t last_ir_command;      /* 最近有效红外帧的命令码。 */
    uint8_t ir_pin_level;         /* PB10当前电平，接收器空闲时通常为1。 */
    uint8_t reserved;             /* 保留字节，用于结构体对齐。 */
} AppInputDiagnostics_t;

/* W25Q64存储操作类型。 */
typedef enum
{
    APP_STORAGE_OP_NONE = 0,           /* 不执行存储操作。 */
    APP_STORAGE_OP_WRITE_PERIODIC,     /* 写入一条周期环境记录。 */
    APP_STORAGE_OP_WRITE_ALARM,        /* 立即写入一条报警记录。 */
    APP_STORAGE_OP_READ_LATEST,        /* 读取最近一条记录。 */
    APP_STORAGE_OP_ERASE_LOG           /* 擦除日志区域。 */
} AppStorageOperation_t;

/* 共享IO任务返回给控制任务的存储执行结果。 */
typedef struct
{
    uint32_t request_id;               /* 用于匹配请求和结果的编号。 */
    AppStorageOperation_t operation;   /* 本次完成的存储操作类型。 */
    AppStatus_t status;                /* 本次存储操作的执行结果。 */
} AppStorageResult_t;

/* 故障来源分类。 */
typedef enum
{
    APP_FAULT_SOURCE_NONE = 0,         /* 没有故障来源。 */
    APP_FAULT_SOURCE_SENSOR,           /* DHT11、光敏或MPU6050故障。 */
    APP_FAULT_SOURCE_SHARED_IO,        /* HC-SR04或共享引脚操作故障。 */
    APP_FAULT_SOURCE_STORAGE           /* W25Q64存储故障。 */
} AppFaultSource_t;

/* 故障事件载荷。 */
typedef struct
{
    AppFaultSource_t source;           /* 指明故障来自哪个模块。 */
    int32_t code;                      /* 驱动层返回的具体错误码。 */
} AppFaultEvent_t;

/* 应用事件；type决定联合体data中哪一个成员有效。 */
typedef struct
{
    AppEventType_t type;               /* 本事件的类型。 */
    uint32_t timestamp_ms;             /* 事件产生时的系统毫秒时间戳。 */
    union
    {
        AppSensorData_t sensor;         /* APP_EVENT_SENSOR_UPDATED使用的数据。 */
        AppDistanceData_t distance;     /* 距离或障碍物事件使用的数据。 */
        AppButtonEvent_t button;        /* APP_EVENT_BUTTON_CHANGED使用的数据。 */
        AppEncoderEvent_t encoder;      /* APP_EVENT_ENCODER_ROTATED使用的数据。 */
        AppIrEvent_t ir;                /* APP_EVENT_IR_KEY_RECEIVED使用的数据。 */
        AppInputDiagnostics_t input_diagnostics; /* APP_EVENT_INPUT_DIAGNOSTICS使用的数据。 */
        AppStorageResult_t storage;     /* APP_EVENT_STORAGE_RESULT使用的数据。 */
        AppFaultEvent_t fault;          /* APP_EVENT_FAULT使用的数据。 */
    } data;                             /* 根据type选择的事件载荷联合体。 */
} AppEvent_t;

/* OLED当前显示页面。 */
typedef enum
{
    APP_UI_PAGE_HOME = 0,               /* 首页，显示系统摘要。 */
    APP_UI_PAGE_SENSOR,                 /* 传感器数据详情页。 */
    APP_UI_PAGE_SECURITY,               /* 布防与报警状态页。 */
    APP_UI_PAGE_SETTINGS                /* 阈值和功能设置页。 */
} AppUiPage_t;

/* 完整UI快照；显示任务收到后不需要读取任何共享状态。 */
typedef struct
{
    uint32_t updated_at_ms;             /* 本快照生成时的系统毫秒时间戳。 */
    AppSystemState_t state;             /* 需要显示的系统工作状态。 */
    AppSensorData_t sensor;             /* 需要显示的最新传感器数据。 */
    AppDistanceData_t distance;         /* 需要显示的距离和障碍物状态。 */
    AppInputDiagnostics_t input_diagnostics; /* 需要显示的红外接收链路诊断数据。 */
    AppUiPage_t page;                   /* 当前选择的OLED页面。 */
    uint8_t armed;                      /* 是否已布防，1表示已布防。 */
    uint8_t storage_ok;                 /* W25Q64是否正常，1表示正常。 */
    uint8_t reserved[2];                /* 保留字节，用于结构体对齐。 */
} AppUiModel_t;

/* RGB与板载LED的显示模式。 */
typedef enum
{
    APP_INDICATOR_OFF = 0,              /* 关闭所有状态灯。 */
    APP_INDICATOR_SOLID,                /* 常亮primary_rgb颜色。 */
    APP_INDICATOR_BLINK,                /* primary_rgb颜色周期闪烁。 */
    APP_INDICATOR_ALTERNATE             /* 两种颜色交替显示。 */
} AppIndicatorPattern_t;

/* 控制任务发给指示灯任务的完整灯效命令。 */
typedef struct
{
    uint32_t primary_rgb;               /* 主颜色，格式为0x00RRGGBB。 */
    uint32_t secondary_rgb;             /* 交替模式使用的第二种颜色。 */
    AppIndicatorPattern_t pattern;      /* 指示灯显示模式。 */
    uint16_t on_time_ms;                /* 点亮或第一种颜色保持时间，单位毫秒。 */
    uint16_t off_time_ms;               /* 熄灭或第二种颜色保持时间，单位毫秒。 */
} AppIndicatorCmd_t;

/* 写入W25Q64的一条环境或报警日志。 */
typedef struct
{
    uint32_t timestamp_ms;              /* 日志生成时的系统毫秒时间戳。 */
    AppSystemState_t state;             /* 生成日志时的系统状态。 */
    AppSensorData_t sensor;             /* 生成日志时的传感器快照。 */
    AppDistanceData_t distance;         /* 生成日志时的距离和障碍物状态。 */
} AppLogRecord_t;

/* 控制任务发送给共享IO任务的存储请求。 */
typedef struct
{
    AppStorageOperation_t operation;    /* 请求执行的W25Q64操作。 */
    uint32_t request_id;                /* 请求编号，用于和完成事件配对。 */
    AppLogRecord_t record;              /* 写操作携带的日志内容。 */
} AppStorageReq_t;

#endif /* APP_TYPES_H */
