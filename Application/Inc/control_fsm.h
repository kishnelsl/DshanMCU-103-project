#ifndef CONTROL_FSM_H
#define CONTROL_FSM_H

#include "app_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 控制状态机的完整私有上下文，只由ControlTask持有和修改。 */
typedef struct
{
    AppUiModel_t ui_model;                    /* 状态机维护的最新系统状态和UI快照。 */
    int16_t previous_accel_mg[3];             /* 上一次有效MPU6050采样的三轴加速度。 */
    AppStorageOperation_t pending_storage_op; /* 等待ControlTask取走的手动存储操作。 */
    uint8_t has_previous_accel;               /* 是否已有可用于差分检测的上次加速度。 */
    uint8_t intrusion_latched;                /* 入侵报警是否已锁存，撤防时清除。 */
    uint8_t motion_latched;                   /* 移动或碰撞报警是否已锁存，撤防时清除。 */
    uint8_t environment_warning;              /* 当前环境阈值是否越界。 */
} ControlFsm_t;

/**
 * @brief 初始化控制状态机的状态、页面和检测基线。
 * @param fsm 待初始化的控制状态机上下文。
 */
void ControlFsm_Init(ControlFsm_t *fsm);

/**
 * @brief 处理一个应用事件并重新计算系统状态。
 * @param fsm 由ControlTask唯一持有的状态机上下文。
 * @param event 待处理的输入、传感器或存储事件。
 */
void ControlFsm_HandleEvent(ControlFsm_t *fsm, const AppEvent_t *event);

/**
 * @brief 根据当前系统状态生成RGB和板载LED灯效命令。
 * @param fsm 当前控制状态机上下文。
 * @param command 用于保存完整灯效命令的指针。
 */
void ControlFsm_BuildIndicator(const ControlFsm_t *fsm, AppIndicatorCmd_t *command);

/**
 * @brief 取出并清除状态机中由用户输入产生的存储操作。
 * @param fsm 当前控制状态机上下文。
 * @return 待执行的存储操作，没有请求时返回APP_STORAGE_OP_NONE。
 */
AppStorageOperation_t ControlFsm_TakeStorageOperation(ControlFsm_t *fsm);

/**
 * @brief 判断给定系统状态是否属于需要立即记录的安防报警。
 * @param state 待检查的系统状态。
 * @return 入侵或移动报警返回1，其他状态返回0。
 */
uint8_t ControlFsm_IsAlarmState(AppSystemState_t state);

#ifdef __cplusplus
}
#endif

#endif /* CONTROL_FSM_H */
