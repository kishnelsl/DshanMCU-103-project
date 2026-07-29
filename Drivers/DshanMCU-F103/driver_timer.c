// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (c) 2008-2023 100askTeam : Dongshan WEI <weidongshan@qq.com> 
 * Discourse:  https://forums.100ask.net
 */

 
/*  Copyright (C) 2008-2023 深圳百问网科技有限公司
 *  All rights reserved
 *
 *
 * 免责声明: 百问网编写的文档，仅供学员学习使用，可以转发或引用(请保留作者信息)，禁止用于商业用途！
 * 免责声明: 百问网编写的程序，可以用于商业用途，但百问网不承担任何后果！
 * 
 * 摘要：
 *			本程序遵循GPL V3协议，使用请遵循协议许可
 *			本程序所用的开发板：	DShanMCU-F103
 *			百问网嵌入式学习平台：https://www.100ask.net
 *			百问网技术交流社区：	https://forums.100ask.net
 *			百问网官方B站：				https://space.bilibili.com/275908810
 *			百问网官方淘宝：			https://100ask.taobao.com
 *			联系我们(E-mail)：	  weidongshan@qq.com
 *
 *			版权所有，盗版必究。
 *  
 * 修改历史     版本号           作者        修改内容
 *-----------------------------------------------------
 * 2023.08.04      v01         百问科技      创建文件
 *-----------------------------------------------------
*/

#include "driver_timer.h"
#include "stm32f1xx_hal.h"

/**
 * @brief 确保Cortex-M3的DWT运行周期计数器已经启动。
 */
static void Timer_EnableCycleCounter(void)
{
    /* 打开内核调试跟踪单元时钟，DWT周期计数器才会运行。 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;

    if ((DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) == 0U)
    {
        DWT->CYCCNT = 0U;
        DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    }
}

/**
 * @brief 读取Cortex-M3内核的32位运行周期计数器。
 * @return 当前CPU周期计数；无符号差值可自然处理32位回绕。
 */
uint32_t system_get_cycles(void)
{
    Timer_EnableCycleCounter();
    return DWT->CYCCNT;
}

/**
 * @brief 获取一微秒对应的CPU周期数。
 * @return 当前系统主频换算得到的每微秒周期数，最小返回1。
 */
uint32_t system_get_cycles_per_us(void)
{
    uint32_t cycles_per_us = SystemCoreClock / 1000000U; /* 一微秒内执行的CPU周期数。 */

    return cycles_per_us == 0U ? 1U : cycles_per_us;
}

/**********************************************************************
 * 函数名称： udelay
 * 功能描述： us级别的延时函数(复制rt-thread的代码)
 * 输入参数： us - 延时多少us
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期        版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/03	     V1.0	  韦东山	      创建
 ***********************************************************************/
void udelay(int us)
{
    uint32_t start_cycles;  /* 延时开始时的CPU周期计数。 */
    uint32_t target_cycles; /* 本次延时需要等待的CPU周期数。 */

    if (us <= 0)
    {
        return;
    }

    target_cycles = (uint32_t)us * system_get_cycles_per_us();
    start_cycles = system_get_cycles();

    /* 无符号减法可在DWT计数器发生32位回绕时继续得到正确的短时间差。 */
    while ((uint32_t)(system_get_cycles() - start_cycles) < target_cycles)
    {
    }
}


/**********************************************************************
 * 函数名称： mdelay
 * 功能描述： ms级别的延时函数
 * 输入参数： ms - 延时多少ms
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期        版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/03	     V1.0	  韦东山	      创建
 ***********************************************************************/
void mdelay(int ms)
{
    for (int i = 0; i < ms; i++)
        udelay(1000);
}

/**********************************************************************
 * 函数名称： system_get_ns
 * 功能描述： 获得系统时间(单位ns)
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 系统时间(单位ns)
 * 修改日期        版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/03	     V1.0	  韦东山	      创建
 ***********************************************************************/
uint64_t system_get_ns(void)
{
    extern TIM_HandleTypeDef htim4; /* CubeMX使用TIM4维护HAL毫秒时基。 */
    uint32_t interrupt_state;       /* 进入临界读取前的全局中断使能状态。 */
    uint32_t tick_ms;               /* HAL维护的完整毫秒计数。 */
    uint32_t counter;               /* TIM4当前微秒级计数器值。 */
    uint32_t period;                /* TIM4一次溢出包含的计数周期数。 */
    uint8_t update_pending;         /* TIM4已经溢出但HAL毫秒计数尚未更新的标志。 */
    uint64_t time_ns;               /* 组合后的64位纳秒时间。 */

    /* 同时读取毫秒计数、硬件计数器和溢出标志，避免跨越1毫秒边界后时间倒退。 */
    interrupt_state = __get_PRIMASK();
    __disable_irq();
    tick_ms = HAL_GetTick();
    counter = __HAL_TIM_GET_COUNTER(&htim4);
    period = __HAL_TIM_GET_AUTORELOAD(&htim4) + 1U;
    update_pending = ((__HAL_TIM_GET_FLAG(&htim4, TIM_FLAG_UPDATE) != RESET) ||
                      (NVIC_GetActive(TIM4_IRQn) != 0U)) ? 1U : 0U;
    __set_PRIMASK(interrupt_state);

    if ((update_pending != 0U) && (counter < (period / 2U)))
    {
        tick_ms++;
    }

    time_ns = (uint64_t)tick_ms * 1000000ULL;
    time_ns += ((uint64_t)counter * 1000000ULL) / period;
    return time_ns;
}


