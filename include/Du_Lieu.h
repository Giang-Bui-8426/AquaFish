#pragma once
#include "config.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <math.h>

// enum struct tuong duong enum class: dung de dinh nghia trang thai.
enum struct FeedMode : uint8_t { IDLE, AUTO, MANUAL }; // 0 cho ăn/cho ăn auto / cho ăn thủ công
enum struct WaterMode : uint8_t { IDLE, DRAIN, PAUSE, FILL,RELIEF};
// error
enum struct Fault : uint8_t { NONE, FOOD_SENSOR, WATER_SENSOR, BAD_START, DRAIN_TIMEOUT, FILL_TIMEOUT, AI_TIMEOUT };
enum struct AILevel : uint8_t { NONE, WEAK, MEDIUM, STRONG };

// Du lieu goc : capacity food  / mực nước / độ ẩn / 
struct SensorData {
  float foodCm = NAN;
  float waterCm = NAN;
  float dirtyPct = NAN;
  uint32_t sampledAt = 0; // time ghi nhận mẫu gần nhất
};

// trang thai hoat dong cua he thong hien tai
struct SystemState {
  FeedMode feed = FeedMode::IDLE;
  WaterMode water = WaterMode::IDLE;
  Fault fault = Fault::NONE;
  AILevel ai = AILevel::NONE;
  uint8_t servoPct = 0, confidence = 0;
  uint16_t feedCount = 0, waterCount = 0; // So lan cho an , và thay nuoc
  uint32_t aiSession = 0;  // Phan biet cac lan cho an AUTO
};

// Python AI stores
struct AIData {
  AILevel level = AILevel::NONE;
  uint8_t confidence = 0;
  uint8_t servoPct = 0;
  uint32_t session = 0;
  uint32_t receivedAt = 0;
};

// Luu tieu thu trong bua an auto
struct MealReport {
  uint16_t session;
  float startCm, endCm;
};

// Bien dung chung, DINH NGHIA mot lan trong sketch.ino.
extern SensorData Sensors;
extern SystemState State;
extern AIData LatestAI;  // Bao ve cung StateMutex
extern SemaphoreHandle_t SensorMutex;
extern SemaphoreHandle_t StateMutex;
extern QueueHandle_t MealQueue;
extern TaskHandle_t FeedHandle;
extern TaskHandle_t WaterHandle;
extern TaskHandle_t HttpAIHandle;

// Notification bit: bat/tat/dung/kich hoat bang nut.
#define CMD_STOP   (1UL << 0) // 00001
#define CMD_ON     (1UL << 1) // 00010
#define CMD_OFF    (1UL << 2) // 00100
#define CMD_BUTTON (1UL << 3) // 01000
#define CMD_AUTO   (1UL << 4) // 10000
#define CMD_RELIEF (1UL << 5)