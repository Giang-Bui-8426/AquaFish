#include "config.h"
#include "Du_Lieu.h"
#include "Sensors.h"
#include "Control.h"
#include "HttpIoT.h"
#include "HttpAI.h"
#include <WiFi.h>
#include <time.h>
#include <Arduino.h>
// Bien chia se; cac module su dung qua extern trong header.
SensorData Sensors;
SystemState State;
AIData LatestAI;
SemaphoreHandle_t SensorMutex = nullptr;
SemaphoreHandle_t StateMutex = nullptr;
QueueHandle_t MealQueue = nullptr;
TaskHandle_t FeedHandle = nullptr;
TaskHandle_t WaterHandle = nullptr;
TaskHandle_t HttpAIHandle = nullptr;

std::atomic<int> DirtyThreshold = DEFAULT_DIRTY_THRESHOLD; // ngưỡng bẩn
std::atomic<int> WeakSeconds = DEFAULT_WEAK_SECONDS; // Số giây tối đa ở mức weak trước khi tắt
std::atomic<int> MaxFoodDropPct = DEFAULT_MAX_FOOD_DROP; ;// Food tối đa cho ăn
std::atomic<int> ManualPWM = DEFAULT_MANUAL_PWM; // PWM mặc đinh khi cho ăn thủ coong

std::atomic<int> WATER_LOW_PCT = 20.0; // Khoảng cách khi nước thấp (%)
std::atomic<int> FOOD_LOW_PCT = 10.0; // Ngưỡng thức ăn thấp (%)
std::atomic<int> WATER_HIGH_PCT = 80.0; // Khoảng cách khi nước thấp (%)
std::atomic<int> FOOD_HIGH_PCT = 80.0;

bool BeginHTTP(HTTPClient& http, NetworkClient& client,const String& url, int connectMs, int readMs) {
  if (!http.begin(client, url)) return false;

  http.setConnectTimeout(connectMs); // giới hạn thời gian chờ kết nối
  http.setTimeout(readMs); // giới hạn thời gian nhận /đọc
  http.useHTTP10(true); // Tranh chunked encoding khi parse truc tiep Stream
  http.addHeader("Accept", "application/json");
  http.addHeader("ngrok-skip-browser-warning", "true");
  if (strlen(AI_API_KEY)) http.addHeader("X-API-Key", AI_API_KEY);
  return true;
}

void setup() {
  Serial.begin(115200);

  SensorMutex = xSemaphoreCreateMutex();
  StateMutex = xSemaphoreCreateMutex();
  MealQueue = xQueueCreate(16, sizeof(MealReport));
  if (!SensorMutex || !StateMutex || !MealQueue) {
    Serial.println("ERROR: cannot create mutex / queue");
    return;
  }

  InitActuators(); // Tat relay, dong servo truoc khi bat task.
  InitSensors();   // GPIO cam bien, nut, buzzer, LED va LCD.
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS, 6);
  // HTTP/Feeding/Water ngu cho su kien
  BaseType_t a = xTaskCreatePinnedToCore(Task_HttpAI, "HttpAI", TASK_HTTP_STACK, nullptr,
                                         TASK_HTTP_PRIORITY, &HttpAIHandle, TASK_NETWORK_CORE);
  BaseType_t b = xTaskCreatePinnedToCore(Task_Water, "Water", TASK_WATER_STACK, nullptr,
                                         TASK_WATER_PRIORITY, &WaterHandle, TASK_CONTROL_CORE);
  BaseType_t c = xTaskCreatePinnedToCore(Task_Feeding, "Feeding", TASK_FEED_STACK, nullptr,
                                         TASK_FEED_PRIORITY, &FeedHandle, TASK_CONTROL_CORE);
  BaseType_t d = xTaskCreatePinnedToCore(Task_Sensor, "Sensor", TASK_SENSOR_STACK, nullptr,
                                         TASK_SENSOR_PRIORITY, nullptr, TASK_CONTROL_CORE);
  BaseType_t e = xTaskCreatePinnedToCore(Task_WebAPI, "WebAPI", TASK_WEB_STACK, nullptr,
                                         TASK_WEB_PRIORITY, nullptr, TASK_NETWORK_CORE);
  if (a != pdPASS || b != pdPASS || c != pdPASS || d != pdPASS || e != pdPASS) {
    Serial.println("ERROR: cannot create 5 tasks");
    // Khong tiep tuc dieu khien neu khoi tao task loi.
  }
}

void loop() {
  // Tat ca xu ly nam trong 5 FreeRTOS Task.
  static uint32_t lastRetry = millis();

  if (WiFi.status() != WL_CONNECTED && millis() - lastRetry >= 10000) {
    Serial.println("ERROR: Connect Error");
    lastRetry = millis();
    WiFi.reconnect();
  }

  vTaskDelay(pdMS_TO_TICKS(1000));
}
