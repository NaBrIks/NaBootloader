#pragma once
#include <stdint.h>

#define configCPU_CLOCK_HZ (150000000UL)
#define configTICK_RATE_HZ 1000
#define configUSE_PREEMPTION 1
#define configUSE_TIME_SLICING 1
#define configMAX_PRIORITIES 8
#define configMINIMAL_STACK_SIZE 256
#define configMAX_TASK_NAME_LEN 16
#define configTOTAL_HEAP_SIZE (48 * 1024)
#define configSUPPORT_DYNAMIC_ALLOCATION 1
#define configSUPPORT_STATIC_ALLOCATION 1
#define configKERNEL_PROVIDED_STATIC_MEMORY 1
#define configUSE_MUTEXES 1
#define configUSE_RECURSIVE_MUTEXES 1
#define configUSE_COUNTING_SEMAPHORES 1
#define configUSE_TIMERS 1
#define configTIMER_TASK_PRIORITY 2
#define configTIMER_QUEUE_LENGTH 8
#define configTIMER_TASK_STACK_DEPTH 512
#define configUSE_NEWLIB_REENTRANT 1
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS 4
#define configNUMBER_OF_CORES 1
#define configUSE_CORE_AFFINITY 0
#define configRUN_MULTIPLE_PRIORITIES 1
#define configUSE_16_BIT_TICKS 0
#define configENABLE_MPU 0
#define configENABLE_TRUSTZONE 0
#define configRUN_FREERTOS_SECURE_ONLY 1
#define configENABLE_FPU 1
#define configENABLE_MVE 0
#define configMAX_SYSCALL_INTERRUPT_PRIORITY 16
#define INCLUDE_vTaskDelay 1
#define INCLUDE_vTaskDelete 1
#define INCLUDE_vTaskSuspend 1
#define INCLUDE_xTaskGetSchedulerState 1
#define INCLUDE_xTaskGetCurrentTaskHandle 1
#define INCLUDE_eTaskGetState 1
#define INCLUDE_uxTaskPriorityGet 1
#define INCLUDE_vTaskPrioritySet 1
#define INCLUDE_xTimerPendFunctionCall 1
#define configUSE_IDLE_HOOK 0
#define configUSE_TICK_HOOK 0
#define INCLUDE_xSemaphoreGetMutexHolder 1

#ifdef __cplusplus
extern "C"
#endif
void nb_rtos_fault(void);
#define configASSERT(value) do { if(!(value)) nb_rtos_fault(); } while(0)

struct _reent;
#ifdef __cplusplus
extern "C"
#endif
void nb_set_reent(struct _reent *value);
#define configSET_TLS_BLOCK(value) nb_set_reent(&(value))
