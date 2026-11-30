/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : freertos.c
  * Description        : Code for freertos applications
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "modbus_tcp_task.h"
#include "modbus_rtu_task.h"
#include "w5500_test_task.h"
#include "http_post_test_task.h"
#include "gateway_data.h"
#include "cmsis_os2.h"
#include <stdio.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */

/* USER CODE END Variables */
/* Definitions for defaultTask */
osThreadId_t defaultTaskHandle;
const osThreadAttr_t defaultTask_attributes = {
  .name = "defaultTask",
  .stack_size = 128 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */

/* USER CODE END FunctionPrototypes */

void StartDefaultTask(void *argument);

void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */
	/* ==========================================
	       INITIALIZE SHARED DATA AND MUTEXES
	       ========================================== */

	    GatewayData_Init();

	    /* ==========================================
	       MODBUS TCP TASK
	       ========================================== */

	    const osThreadAttr_t modbus_tcp_attr = {
	        .name = "ModbusTCP",
	        .stack_size = 2048,
	        .priority = osPriorityNormal
	    };

	    osThreadId_t modbusTCPHandle =
	        osThreadNew(ModbusTCPTask, NULL, &modbus_tcp_attr);

	    if (modbusTCPHandle == NULL)
	    {
	        printf("[ERROR] Cannot create Modbus TCP task!\r\n");
	        Error_Handler();
	    }

	    /* ==========================================
	       MODBUS RTU TASK
	       ========================================== */

	    const osThreadAttr_t modbus_rtu_attr = {
	        .name = "ModbusRTU",
	        .stack_size = 2048,
	        .priority = osPriorityNormal
	    };

	    osThreadId_t modbusRTUHandle =
	        osThreadNew(ModbusRTUTask, NULL, &modbus_rtu_attr);

	    if (modbusRTUHandle == NULL)
	    {
	        printf("[ERROR] Cannot create Modbus RTU task!\r\n");
	        Error_Handler();
	    }

	    /* ==========================================
	       HTTP POST TASK
	       ========================================== */

	    const osThreadAttr_t http_post_attr = {
	        .name = "HTTPPost",
	        .stack_size = 3072,
	        .priority = osPriorityBelowNormal
	    };

	    osThreadId_t httpPostHandle =
	        osThreadNew(HTTP_PostTestTask, NULL, &http_post_attr);

	    if (httpPostHandle == NULL)
	    {
	        printf("[ERROR] Cannot create HTTP POST task!\r\n");
	        Error_Handler();
	    }

	    printf("[FREERTOS] All gateway tasks created\r\n");
  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */

  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of defaultTask */
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */

  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}

/* USER CODE BEGIN Header_StartDefaultTask */
/**
  * @brief  Function implementing the defaultTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void *argument)
{
  /* USER CODE BEGIN StartDefaultTask */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END StartDefaultTask */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

/* USER CODE END Application */

