#pragma once
#include "freertos/FreeRTOS.h"
typedef void (*TaskFunction_t)(void *);
#define tskNO_AFFINITY 0x7FFFFFFF
#define tskIDLE_PRIORITY 0
typedef enum { eRunning = 0, eReady = 1, eBlocked = 2, eSuspended = 3, eDeleted = 4 } eTaskState;
typedef uint64_t configRUN_TIME_COUNTER_TYPE;
typedef struct {
  TaskHandle_t xHandle;
  const char *pcTaskName;
  UBaseType_t uxCurrentPriority;
  configRUN_TIME_COUNTER_TYPE ulRunTimeCounter;
} TaskStatus_t;
inline void vTaskDelay(TickType_t) {}
inline void taskYIELD() {}
inline int xPortGetCoreID() { return 0; }
inline TaskHandle_t xTaskGetCurrentTaskHandle() { return nullptr; }
inline TaskHandle_t xTaskGetCurrentTaskHandleForCore(BaseType_t) { return nullptr; }
inline const char *pcTaskGetName(TaskHandle_t) { return "loopTask"; }
inline eTaskState eTaskGetState(TaskHandle_t) { return eRunning; }
inline uint32_t ulTaskNotifyTake(BaseType_t, TickType_t) { return 1; }
inline BaseType_t xTaskNotifyGive(TaskHandle_t) { return pdPASS; }
inline BaseType_t xTaskCreate(
    void (*)(void *), const char *, uint32_t, void *, UBaseType_t, TaskHandle_t *) {
  return pdPASS;
}
inline UBaseType_t uxTaskGetSystemState(TaskStatus_t *, UBaseType_t, configRUN_TIME_COUNTER_TYPE *) {
  return 0;
}
