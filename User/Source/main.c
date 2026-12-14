/**
  ******************************************************************************
  * @file    Templates/Src/main.c 
  * @author  MCD Application Team
  * @brief   Main program body
  ******************************************************************************
  * @attention
  *
  * <h2><center>&copy; Copyright (c) 2016 STMicroelectronics.
  * All rights reserved.</center></h2>
  *
  * This software component is licensed by ST under BSD 3-Clause license,
  * the "License"; You may not use this file except in compliance with the
  * License. You may obtain a copy of the License at:
  *                        opensource.org/licenses/BSD-3-Clause
  *
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include <stdio.h>
#include "sys/delay.h"
#include "Led/led.h"
#include "uart/uart.h"
#include "at24c02/at24c02.h"
#include "task/task.h"
#include "task/task_exec.h"
#include "Tm1650/tm1650.h"
#include "i2c/i2c.h"
#include "FM225/fm225_uart.h"
#include "FM225/door_lock.h"
#include "servo/servo.h"
#include "servo/servo_motor.h"
#include "ZW83080/zw83080.h"
#include "ZW83080/zw83080_debug.h"
#include "ZW83080/zw83080_flow.h"
#include "ZW83080/zw83080_port.h"
#include "ZW83080/zw83080_proto.h"


void SystemClock_Config(void);

/* Private functions ---------------------------------------------------------*/

//要写入到25QXX的字符串数组
const uint8_t text_buf[]="www.baidu.com";
#define TEXT_LEN sizeof(text_buf)
uint8_t buf[30];




int main(void)
{
	
	HAL_Init();

	/* Configure the system clock */
	SystemClock_Config();

	delay_init(72);

	/* Add your application code here */
	uart_init();  // 串口初始化

	i2c_init();
	
	TM1650_Init();
   if (TM1650_Init() != HAL_OK) {
        printf("TM1650 init failed\r\n");
    } else {
        printf("TM1650 ready\r\n");
    } 
	/* Row/column order follows the keypad wiring. Edit this table to match its labels. */
static const char keypad_layout[4][4] = {
    {'1', '2', '3', 'A'},
    {'4', '5', '6', 'B'},
    {'7', '8', '9', 'C'},
    {'*', '0', '#', 'D'}
};

static void keypad_uart_service(void)
{
    static uint32_t last_poll;
    static char candidate, stable;
    uint32_t now = HAL_GetTick();
    uint8_t raw;
    char key = 0;

    if (now - last_poll < 10U) return;
    last_poll = now;
    if (TM1650_ReadKeyRaw(&raw) != HAL_OK) {
        candidate = stable;
        return;
    }
    /* Press codes: 44..47, 4C..4F, 54..57, 5C..5F (hex). */
    if ((raw & 0xE4U) == 0x44U) {
        key = keypad_layout[(raw >> 3) & 3U][raw & 3U];
    }
    /* Accept a press or release after two matching samples. */
    if (key != candidate) {
        candidate = key;
    } else if (key != stable) {
        stable = key;
        if (key != 0) {
            printf("%c\r\n", key);
        }
    }
}
	
	printf("TM1650按键测试开始\r\n");
	
//	// 使能串口的空闲中断
//  __HAL_UART_ENABLE_IT(&uartDma, UART_IT_IDLE);
//	// 开启串口的DMA接收
//  HAL_UART_Receive_DMA(&uartDma, uartDmaRecvBuffer, BUFFER_LEN);
//	
//	// 任务的注册
//	task_register("led_task", 
//                     NULL, 
//                     ledTaskCallBack,
//                     500);
//	task_register("key_task", 
//                     keyTaskRunStataCheck, 
//                     keyTaskCallBack,
//                     0);
//	task_register("uart_task", 
//                     uartTaskRunStataCheck, 
//                     uartTaskCallBack,
//                     0);

//	printf("hardware init finished\n");
	
  /* Infinite loop */
	uint32_t key;
	
	while (1)
    {
        
    }

}


/**
  * @brief  System Clock Configuration
  *         The system Clock is configured as follow : 
  *            System Clock source            = PLL (HSE)
  *            SYSCLK(Hz)                     = 24000000
  *            HCLK(Hz)                       = 24000000
  *            AHB Prescaler                  = 1
  *            APB1 Prescaler                 = 1
  *            APB2 Prescaler                 = 1
  *            HSE Frequency(Hz)              = 8000000
  *            HSE PREDIV1                    = 2
  *            PLLMUL                         = 6
  *            Flash Latency(WS)              = 0
  * @param  None
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_ClkInitTypeDef clkinitstruct = {0};
  RCC_OscInitTypeDef oscinitstruct = {0};
  
  /* Enable HSE Oscillator and activate PLL with HSE as source */
  oscinitstruct.OscillatorType  = RCC_OSCILLATORTYPE_HSE;
  oscinitstruct.HSEState        = RCC_HSE_ON;
  oscinitstruct.HSEPredivValue  = RCC_HSE_PREDIV_DIV1;
	oscinitstruct.HSIState = RCC_HSI_ON;
  oscinitstruct.PLL.PLLState    = RCC_PLL_ON;
  oscinitstruct.PLL.PLLSource   = RCC_PLLSOURCE_HSE;
  oscinitstruct.PLL.PLLMUL      = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&oscinitstruct)!= HAL_OK)
  {
    /* Initialization Error */
    while(1); 
  }

  /* Select PLL as system clock source and configure the HCLK, PCLK1 and PCLK2 
     clocks dividers */
  clkinitstruct.ClockType = (RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2);
  clkinitstruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  clkinitstruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  clkinitstruct.APB2CLKDivider = RCC_HCLK_DIV1;
  clkinitstruct.APB1CLKDivider = RCC_HCLK_DIV2;  
  if (HAL_RCC_ClockConfig(&clkinitstruct, FLASH_LATENCY_2)!= HAL_OK)
  {
    /* Initialization Error */
    while(1); 
  }
}


#ifdef  USE_FULL_ASSERT

/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t* file, uint32_t line)
{ 
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */

  /* Infinite loop */
  while (1)
  {
  }
}
#endif

void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

/**
  * @}
  */

/**
  * @}
  */

/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/
