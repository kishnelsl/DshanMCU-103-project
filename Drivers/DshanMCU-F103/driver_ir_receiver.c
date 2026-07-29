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

#include "driver_ir_receiver.h"
#include "driver_lcd.h"
#include "driver_timer.h"
#include "stm32f1xx_hal.h"
#include "tim.h"

/* 环形缓冲区: 用来保存解析出来的按键,可以防止丢失 */
#define BUF_LEN 128
static volatile unsigned char g_KeysBuf[BUF_LEN]; /* 中断写入、任务读取的红外按键环形缓冲区。 */
static volatile int g_KeysBuf_R;                /* 红外按键环形缓冲区的读索引。 */
static volatile int g_KeysBuf_W;                /* 红外按键环形缓冲区的写索引。 */

static uint32_t g_IRReceiverIRQ_Timers[68]; /* 一帧NEC数据的68个边沿CPU周期时间戳。 */
static uint8_t g_IRReceiverIRQ_Cnt = 0U;    /* 当前帧已经记录的边沿数量。 */
static volatile uint32_t g_IRReceiverEdgeCount = 0U;       /* PB10双边沿中断累计次数。 */
static volatile uint32_t g_IRReceiverFrameOkCount = 0U;    /* 成功解析的完整NEC帧累计次数。 */
static volatile uint32_t g_IRReceiverFrameErrorCount = 0U; /* 解析失败的NEC帧累计次数。 */
static volatile uint8_t g_IRReceiverLastDevice = 0U;       /* 最近有效帧的设备地址。 */
static volatile uint8_t g_IRReceiverLastCommand = 0U;      /* 最近有效帧的命令码。 */

#define NEXT_POS(x) ((x+1) % BUF_LEN)

/**
 * @brief 判断一个CPU周期差是否落在指定微秒范围内。
 * @param pulse_cycles 待检查的CPU周期差值。
 * @param minimum_us 允许的最短脉宽，单位微秒。
 * @param maximum_us 允许的最长脉宽，单位微秒。
 * @return 脉宽在范围内返回1，否则返回0。
 */
static uint8_t IRReceiver_IsPulseInRange(uint32_t pulse_cycles,
                                         uint32_t minimum_us,
                                         uint32_t maximum_us)
{
    uint32_t cycles_per_us = system_get_cycles_per_us(); /* 一微秒对应的CPU周期数。 */

    return ((pulse_cycles >= (minimum_us * cycles_per_us)) &&
            (pulse_cycles <= (maximum_us * cycles_per_us))) ? 1U : 0U;
}

/* 辅助函数 */

/**********************************************************************
 * 函数名称： isKeysBufEmpty
 * 功能描述： 环形缓冲区是否空
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 1-空, 0-非空
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static int isKeysBufEmpty(void)
{
	return (g_KeysBuf_R == g_KeysBuf_W);
}

/**********************************************************************
 * 函数名称： isKeysBufFull
 * 功能描述： 环形缓冲区是否满
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 1-满, 0-未满
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static int isKeysBufFull(void)
{
	return (g_KeysBuf_R == NEXT_POS(g_KeysBuf_W));
}

/**********************************************************************
 * 函数名称： PutKeyToBuf
 * 功能描述： 把按键数据写入环形缓冲区
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static void PutKeyToBuf(unsigned char key)
{
	if (!isKeysBufFull())
	{
		g_KeysBuf[g_KeysBuf_W] = key;
		g_KeysBuf_W = NEXT_POS(g_KeysBuf_W);
	}
}

/**********************************************************************
 * 函数名称： GetKeyFromBuf
 * 功能描述： 从环形缓冲区读取按键数据
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 0xff - 读不到数据, 其他值-按键值(device或key)
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static unsigned char GetKeyFromBuf(void)
{
	unsigned char key = 0xff;
	if (!isKeysBufEmpty())
	{
		key = g_KeysBuf[g_KeysBuf_R];
		g_KeysBuf_R = NEXT_POS(g_KeysBuf_R);
	}
	return key;
}

/**********************************************************************
 * 函数名称： IRReceiver_IRQTimes_Parse
 * 功能描述： 解析中断回调函数里记录的时间序列,得到的device和key放入环形缓冲区
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 0 - 成功, (-1) - 失败
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static int IRReceiver_IRQTimes_Parse(void)
{
	uint32_t pulse_cycles;       /* 当前分析的相邻边沿CPU周期差值。 */
	uint8_t bit_index;           /* 当前解析的NEC数据位索引。 */
	uint8_t rising_edge_index;   /* 当前数据位高脉冲起始边沿索引。 */
	uint8_t falling_edge_index;  /* 当前数据位高脉冲结束边沿索引。 */
	uint8_t datas[4] = {0U};     /* 依次保存地址、地址反码、命令、命令反码。 */
	uint8_t data = 0U;           /* 正在组合的当前字节。 */
	uint8_t bits = 0U;           /* 当前字节已经组合的数据位数。 */
	uint8_t byte_index = 0U;     /* 当前正在组合的字节索引。 */

	/* 1. 判断前导码 : 9ms的低脉冲, 4.5ms高脉冲  */
	pulse_cycles = g_IRReceiverIRQ_Timers[1] - g_IRReceiverIRQ_Timers[0];
	if (IRReceiver_IsPulseInRange(pulse_cycles, 8000U, 10000U) == 0U)
	{
		return -1;
	}

	pulse_cycles = g_IRReceiverIRQ_Timers[2] - g_IRReceiverIRQ_Timers[1];
	if (IRReceiver_IsPulseInRange(pulse_cycles, 3500U, 5500U) == 0U)
	{
		return -1;
	}

	/* 2. 解析数据 */
	for (bit_index = 0U; bit_index < 32U; bit_index++)
	{
		rising_edge_index = (uint8_t)(3U + (bit_index * 2U));
		falling_edge_index = (uint8_t)(rising_edge_index + 1U);
		pulse_cycles = g_IRReceiverIRQ_Timers[falling_edge_index] -
		               g_IRReceiverIRQ_Timers[rising_edge_index];

		/* NEC逻辑0的高电平约560us，逻辑1约1690us；异常脉宽直接判为坏帧。 */
		if ((IRReceiver_IsPulseInRange(pulse_cycles, 300U, 900U) == 0U) &&
		    (IRReceiver_IsPulseInRange(pulse_cycles, 1200U, 2200U) == 0U))
		{
			return -1;
		}

		data = (uint8_t)(data << 1);
		bits++;
		if (pulse_cycles > (1000U * system_get_cycles_per_us()))
		{
			/* 得到了数据1 */
			data |= 1U;
		}

		if (bits == 8U)
		{
			datas[byte_index] = data;
			byte_index++;
			data = 0U;
			bits = 0U;
		}
	}

	/* 判断数据正误 */
	if (((uint8_t)(datas[0] ^ datas[1]) != 0xFFU) ||
	    ((uint8_t)(datas[2] ^ datas[3]) != 0xFFU))
	{
        return -1;
	}

	PutKeyToBuf(datas[0]);
	PutKeyToBuf(datas[2]);
	g_IRReceiverLastDevice = datas[0];
	g_IRReceiverLastCommand = datas[2];
    return 0;
}

/**********************************************************************
 * 函数名称： isRepeatedKey
 * 功能描述： 解析中断回调函数里记录的时间序列,判断是否重复码
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 1 - 是, (0) - 不是
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static int isRepeatedKey(void)
{
	uint32_t pulse_cycles; /* 重复帧相邻边沿的CPU周期差值。 */

	/* 1. 判断重复码 : 9ms的低脉冲, 2.25ms高脉冲  */
	pulse_cycles = g_IRReceiverIRQ_Timers[1] - g_IRReceiverIRQ_Timers[0];
	if (IRReceiver_IsPulseInRange(pulse_cycles, 8000U, 10000U) == 0U)
	{
		return 0;
	}

	pulse_cycles = g_IRReceiverIRQ_Timers[2] - g_IRReceiverIRQ_Timers[1];
	if (IRReceiver_IsPulseInRange(pulse_cycles, 1900U, 2700U) == 0U)
	{
		return 0;
	}	

	return 1;
}

/**********************************************************************
 * 函数名称： IRReceiver_IRQ_Callback
 * 功能描述： 红外接收器的中断回调函数,记录中断时刻
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
void IRReceiver_IRQ_Callback(void)
{
    uint32_t current_cycles;                 /* 当前红外边沿的CPU周期时间戳。 */
    uint32_t idle_timeout_cycles;            /* 判断新帧所用的100毫秒周期阈值。 */
    static uint32_t previous_cycles = 0U;    /* 上一个红外边沿的CPU周期时间戳。 */

	/* 1. 记录中断发生的时刻 */	
	current_cycles = system_get_cycles();
	idle_timeout_cycles = 100000U * system_get_cycles_per_us();
	g_IRReceiverEdgeCount++;
    
    /* 一次按键的最长数据 = 引导码 + 32个数据"1" = 9+4.5+2.25*32 = 85.5ms
     * 如果当前中断的时刻, 举例上次中断的时刻超过这个时间, 以前的数据就抛弃
     */
    if ((uint32_t)(current_cycles - previous_cycles) > idle_timeout_cycles)
    {
        g_IRReceiverIRQ_Cnt = 0U;
    }
    previous_cycles = current_cycles;
    
	g_IRReceiverIRQ_Timers[g_IRReceiverIRQ_Cnt] = current_cycles;

	/* 2. 累计中断次数 */
	g_IRReceiverIRQ_Cnt++;

	/* 3. 次数达标后, 解析数据, 放入buffer */
	if (g_IRReceiverIRQ_Cnt == 4U)
	{
		/* 是否重复码 */
		if (isRepeatedKey())
		{
			/* device: 0, val: 0, 表示重复码 */
			PutKeyToBuf(0);
			PutKeyToBuf(0);
			g_IRReceiverFrameOkCount++;
			g_IRReceiverIRQ_Cnt = 0U;
		}
	}
	if (g_IRReceiverIRQ_Cnt == 68U)
	{
		if (IRReceiver_IRQTimes_Parse() == 0)
		{
			g_IRReceiverFrameOkCount++;
		}
		else
		{
			g_IRReceiverFrameErrorCount++;
		}
		g_IRReceiverIRQ_Cnt = 0U;
	}
}


/**********************************************************************
 * 函数名称： IRReceiver_Init
 * 功能描述： 红外接收器的初始化函数
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
void IRReceiver_Init(void)
{
    uint8_t buffer_index; /* 清空红外按键环形缓冲区时使用的索引。 */

    /* 先启动独立于TIM4毫秒时基的CPU周期计数器。 */
    (void)system_get_cycles();

    g_KeysBuf_R = 0;
    g_KeysBuf_W = 0;
    g_IRReceiverIRQ_Cnt = 0U;
    g_IRReceiverEdgeCount = 0U;
    g_IRReceiverFrameOkCount = 0U;
    g_IRReceiverFrameErrorCount = 0U;
    g_IRReceiverLastDevice = 0U;
    g_IRReceiverLastCommand = 0U;

    for (buffer_index = 0U; buffer_index < BUF_LEN; buffer_index++)
    {
        g_KeysBuf[buffer_index] = 0U;
    }

    /* PB10在MX_GPIO_Init()中已经被配置为双边沿触发，并使能了EXTI15_10中断。 */
#if 0
    /*Configure GPIO pin : PB10 */
    GPIO_InitStruct.Pin = GPIO_PIN_10;
    GPIO_InitStruct.Mode = GPIO_MODE_EVT_RISING_FALLING;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
#endif
}

/**********************************************************************
 * 函数名称： IRReceiver_Read
 * 功能描述： 红外接收器的读取函数
 * 输入参数： 无
 * 输出参数： pDev  - 用来保存设备ID
 *            pData - 用来保存按键码
 * 返 回 值： 0 - 成功, (-1) - 失败(无数据)
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
int IRReceiver_Read(uint8_t *pDev, uint8_t *pData)
{
    if ((pDev == NULL) || (pData == NULL))
        return -1;

    if (isKeysBufEmpty())
        return -1;
    
    *pDev  = GetKeyFromBuf();
    *pData = GetKeyFromBuf();
    return 0;
}

/**
 * @brief 获取红外接收器的只读诊断快照。
 * @param diagnostics 保存中断、解码和最近按键信息的结构体指针。
 */
void IRReceiver_GetDiagnostics(IRReceiver_Diagnostics_t *diagnostics)
{
    uint32_t interrupt_state; /* 复制ISR更新数据前的全局中断状态。 */

    if (diagnostics == NULL)
    {
        return;
    }

    interrupt_state = __get_PRIMASK();
    __disable_irq();
    diagnostics->edge_count = g_IRReceiverEdgeCount;
    diagnostics->frame_ok_count = g_IRReceiverFrameOkCount;
    diagnostics->frame_error_count = g_IRReceiverFrameErrorCount;
    diagnostics->last_device = g_IRReceiverLastDevice;
    diagnostics->last_command = g_IRReceiverLastCommand;
    diagnostics->pin_level = HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_10) == GPIO_PIN_SET ? 1U : 0U;
    diagnostics->reserved = 0U;
    __set_PRIMASK(interrupt_state);
}

/**********************************************************************
 * 函数名称： IRReceiver_CodeToString
 * 功能描述： 把接收到的按键码转换为按键名字
 * 输入参数： code - 按键码
 * 输出参数： 无
 * 返 回 值： NULL - 未识别的按键码; 其他值 - 按键名字
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
const char *IRReceiver_CodeToString(uint8_t code)
{
    const uint8_t codes[]= {0xa2, 0xe2, 0x22, 0x02, 0xc2, 0xe0, 0xa8, 0x90, \
                            0x68, 0x98, 0xb0, 0x30, 0x18, 0x7a, 0x10, 0x38, \
                            0x5a, 0x42, 0x4a, 0x52, 0x00};
    const char *names[]= {"Power", "Menu", "Test", "+", "Return", "Left", "Play", "Right", \
                            "0", "-", "C", "1", "2", "3", "4", "5", \
                            "6", "7", "8", "9", "Repeat"};
    int i;
    
    for (i = 0; i < sizeof(codes)/sizeof(codes[0]); i++)
    {
        if (code == codes[i])
        {
            return names[i];
        }
    }
    return "Error";
}


/**********************************************************************
 * 函数名称： IRReceiver_Test
 * 功能描述： 红外接收器测试程序
 * 输入参数： 无
 * 输出参数： 无
 *            无
 * 返 回 值： 无
 * 修改日期        版本号     修改人        修改内容
 * -----------------------------------------------
 * 2023/08/04        V1.0     韦东山       创建
 ***********************************************************************/
void IRReceiver_Test(void)
{
    uint8_t dev, data;
    int len;
	
    IRReceiver_Init();

    while (1)
    {
        LCD_PrintString(0, 0, "IR Receiver: ");        
        LCD_PrintString(0, 2, "Device  Data");

        if (!IRReceiver_Read(&dev, &data))
        {
            LCD_PrintString(0, 4, "                ");
            LCD_PrintHex(0, 4, dev, 1);
            LCD_PrintHex(8, 4, data, 1);
            LCD_PrintString(0, 6, "                ");
            len = LCD_PrintString(0, 6, "Key name: ");
            LCD_PrintString(len, 6, IRReceiver_CodeToString(data));
        }
    }
}

