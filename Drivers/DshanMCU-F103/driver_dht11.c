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

#include "driver_dht11.h"
#include "driver_lcd.h"
#include "driver_timer.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32f1xx_hal.h"


/* 控制GPIO读取DHT11的数据 
 * 1. 主机发出至少18MS的低脉冲: start信号
 * 2. start信号变为高, 20-40us之后, dht11会拉低总线维持80us
      然后拉高80us: 回应信号
 * 3. 之后就是数据, 逐位发送
 *    bit0 : 50us低脉冲, 26-28us高脉冲
 *    bit1 : 50us低脉冲, 70us高脉冲
 * 4. 数据有40bit: 8bit湿度整数数据+8bit湿度小数数据
                   +8bit温度整数数据+8bit温度小数数据
                   +8bit校验和
 */


/* 先实现GPIO的基本操作 */
/**********************************************************************
 * 函数名称： DHT11_PinCfgAsOutput
 * 功能描述： 把DHT11的数据引脚配置为输出
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期        版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static void DHT11_PinCfgAsOutput(void)
{
    GPIO_InitTypeDef gpio_init = {0}; /* PA1开漏输出模式的GPIO初始化参数。 */

    /* 先把输出锁存器置高，再切换成开漏输出，避免模式切换时产生低脉冲。 */
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_1, GPIO_PIN_SET);
    gpio_init.Pin = GPIO_PIN_1;
    gpio_init.Mode = GPIO_MODE_OUTPUT_OD;
    gpio_init.Pull = GPIO_NOPULL;
    gpio_init.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &gpio_init);
}

/**********************************************************************
 * 函数名称： DHT11_PinCfgAsInput
 * 功能描述： 把DHT11的数据引脚配置为输入
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期        版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static void DHT11_PinCfgAsInput(void)
{
    GPIO_InitTypeDef gpio_init = {0}; /* PA1上拉输入模式的GPIO初始化参数。 */

    /* 释放开漏输出并启用输入上拉，让DHT11能够主动拉低数据线。 */
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_1, GPIO_PIN_SET);
    gpio_init.Pin = GPIO_PIN_1;
    gpio_init.Mode = GPIO_MODE_INPUT;
    gpio_init.Pull = GPIO_PULLUP;
    gpio_init.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &gpio_init);
}

/**********************************************************************
 * 函数名称： DHT11_PinSet
 * 功能描述： 设置DHT11的数据引脚的输出值
 * 输入参数： val - 输出电平
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期        版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static void DHT11_PinSet(int val)
{
	if (val)
		HAL_GPIO_WritePin(GPIOA, GPIO_PIN_1, GPIO_PIN_SET);
	else
		HAL_GPIO_WritePin(GPIOA, GPIO_PIN_1, GPIO_PIN_RESET);
}

/**********************************************************************
 * 函数名称： DHT11_PinRead
 * 功能描述： 读取DHT11的数据引脚
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 1-高电平, 0-低电平
 * 修改日期        版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static int DHT11_PinRead(void)
{
    if (GPIO_PIN_SET == HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_1))
		return 1;
	else
		return 0;
}


/* 再来实现DHT11的读操作 */
/**********************************************************************
 * 函数名称： DHT11_StartLowPulse
 * 功能描述： 拉低数据线20毫秒并在调度器运行时主动让出CPU
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static void DHT11_StartLowPulse(void)
{
	DHT11_PinCfgAsOutput();
	DHT11_PinSet(0);

    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        vTaskDelay(pdMS_TO_TICKS(20U));
    }
    else
    {
        mdelay(20);
    }
}


/**********************************************************************
 * 函数名称： DHT11_Wait_Ack
 * 功能描述： 等待DHT11的回应信号
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 1-无响应, 0-有响应
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static int DHT11_Wait_Ack(void)
{
	udelay(60);
	return DHT11_PinRead();
}

/**********************************************************************
 * 函数名称： DHT11_WaitFor_Val
 * 功能描述： 在指定时间内等待数据引脚变为某个值
 * 输入参数： val - 期待数据引脚变为这个值
 *            timeout_us - 超时时间(单位us)
 * 输出参数： 无
 * 返 回 值： 0-成功, (-1) - 失败
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static int DHT11_WaitFor_Val(int val, int timeout_us)
{
	while (timeout_us--)
	{
		if (DHT11_PinRead() == val)
			return 0; /* ok */
		udelay(1);
	}
	return -1; /* err */
}

/**********************************************************************
 * 函数名称： DHT11_ReadByte
 * 功能描述： 读取DHT11的一个字节数据
 * 输入参数： byte_value - 保存读取结果的字节指针
 * 输出参数： byte_value指向的字节
 * 返 回 值： 0成功，负数表示具体超时或参数错误
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
static int DHT11_ReadByte(uint8_t *byte_value)
{
	uint8_t bit_index; /* 当前读取的数据位索引。 */
	uint8_t data = 0U; /* 正在组合的一个DHT11数据字节。 */

	if (byte_value == NULL)
	{
		return DHT11_ERROR_INVALID_ARGUMENT;
	}
	
	for (bit_index = 0U; bit_index < 8U; bit_index++)
	{
		if (DHT11_WaitFor_Val(1, 120) != 0)
		{
			return DHT11_ERROR_BIT_HIGH_TIMEOUT;
		}
		udelay(40);
		data = (uint8_t)(data << 1);
		if (DHT11_PinRead() == 1)
		{
			data |= 1U;
		}
		
		if (DHT11_WaitFor_Val(0, 120) != 0)
		{
			return DHT11_ERROR_BIT_LOW_TIMEOUT;
		}
	}
	
	*byte_value = data;
	return DHT11_STATUS_OK;
}



/* 公开的函数 */

/**********************************************************************
 * 函数名称： DHT11_Init
 * 功能描述： DHT11的初始化函数
 * 输入参数： 无
 * 输出参数： 无
 * 返 回 值： 无
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
void DHT11_Init(void)
{
	DHT11_PinCfgAsOutput();
	DHT11_PinSet(1);
	//mdelay(2000);
}


/**********************************************************************
 * 函数名称： DHT11_Read
 * 功能描述： 读取DHT11的温度/湿度
 * 输入参数： hum、temp必须为有效输出指针
 * 输出参数： hum  - 用于保存湿度值
 *            temp - 用于保存温度值
 * 返 回 值： 0 - 成功, (-1) - 失败
 * 修改日期：      版本号     修改人	      修改内容
 * -----------------------------------------------
 * 2023/08/04	     V1.0	  韦东山	      创建
 ***********************************************************************/
int DHT11_Read(int *hum, int *temp)
{
	uint8_t hum_m = 0U;     /* 湿度整数部分。 */
	uint8_t hum_n = 0U;     /* 湿度小数部分。 */
	uint8_t temp_m = 0U;    /* 温度整数部分。 */
	uint8_t temp_n = 0U;    /* 温度小数部分。 */
	uint8_t check = 0U;     /* DHT11发送的校验字节。 */
	uint8_t scheduler_suspended = 0U; /* 是否已为4毫秒数据阶段暂停任务切换。 */
	int read_status;        /* 当前读取阶段返回的详细状态。 */

	if ((hum == NULL) || (temp == NULL))
	{
		return DHT11_ERROR_INVALID_ARGUMENT;
	}
	
	DHT11_StartLowPulse();

    /* 20毫秒启动低脉冲已经让出CPU，只保护释放总线后的短数据阶段。 */
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        vTaskSuspendAll();
        scheduler_suspended = 1U;
    }
	DHT11_PinSet(1);
	DHT11_PinCfgAsInput();
	
	if (0 != DHT11_Wait_Ack())
	{
		read_status = DHT11_ERROR_NO_ACK;
		goto read_finished;
	}

	if (0 != DHT11_WaitFor_Val(1, 120))  /* 等待ACK变为高电平。 */
	{
		read_status = DHT11_ERROR_ACK_HIGH_TIMEOUT;
		goto read_finished;
	}

	if (0 != DHT11_WaitFor_Val(0, 120))  /* 数据阶段等待第一个低电平。 */
	{
		read_status = DHT11_ERROR_DATA_START_TIMEOUT;
		goto read_finished;
	}

	read_status = DHT11_ReadByte(&hum_m);
	if (read_status != DHT11_STATUS_OK)
	{
		goto read_finished;
	}
	read_status = DHT11_ReadByte(&hum_n);
	if (read_status != DHT11_STATUS_OK)
	{
		goto read_finished;
	}
	read_status = DHT11_ReadByte(&temp_m);
	if (read_status != DHT11_STATUS_OK)
	{
		goto read_finished;
	}
	read_status = DHT11_ReadByte(&temp_n);
	if (read_status != DHT11_STATUS_OK)
	{
		goto read_finished;
	}
	read_status = DHT11_ReadByte(&check);
	if (read_status != DHT11_STATUS_OK)
	{
		goto read_finished;
	}

	if ((uint8_t)(hum_m + hum_n + temp_m + temp_n) == check)
	{
		*hum  = hum_m;
		*temp = temp_m;
		read_status = DHT11_STATUS_OK;
	}
	else
	{
		read_status = DHT11_ERROR_CHECKSUM;
	}

read_finished:
	/* 无论在哪个阶段退出，都恢复空闲高电平，保证下次采样能重新启动。 */
	DHT11_PinCfgAsOutput();
	DHT11_PinSet(1);
	if (scheduler_suspended != 0U)
	{
		(void)xTaskResumeAll();
	}
	return read_status;
}


/**********************************************************************
 * 函数名称： DHT11_Test
 * 功能描述： DHT11测试程序
 * 输入参数： 无
 * 输出参数： 无
 *            无
 * 返 回 值： 无
 * 修改日期        版本号     修改人        修改内容
 * -----------------------------------------------
 * 2023/08/04        V1.0     韦东山       创建
 ***********************************************************************/
void DHT11_Test(void)
{
	int hum, temp;
    int len;
	
	DHT11_Init();
	
	while (1)
	{
		if (DHT11_Read(&hum, &temp) !=0 )
		{
			//printf("\n\rdht11 read err!\n\r");
			DHT11_Init();
		}
		else
		{
			LCD_PrintString(0, 0, "DHT11:");
            LCD_PrintString(0, 2, "Humidity Temp");
            len = LCD_PrintSignedVal(0, 4, hum);
            LCD_PutChar(len, 4, '%');
            LCD_PrintSignedVal(9, 4, temp);
		}
		mdelay(2000);  /* 读取周期是2S, 不能读太频繁 */
	}
}



