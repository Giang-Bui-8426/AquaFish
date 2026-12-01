#pragma once
#include <Arduino.h>
#include <atomic>

#define WIFI_SSID "Wokwi-GUEST"
#define WIFI_PASS ""

#define HTTP_URL "http://host.wokwi.internal:8000"

#define IOT_HTTP_URL HTTP_URL "/api/device"
#define IOT_HTTP_POLL_MS    500
#define IOT_HTTP_CONNECT_MS 2500
#define IOT_HTTP_READ_MS    3000

// HTTP PYTHON AI
#define AI_HTTP_URL  HTTP_URL "/api/feeding"
#define AI_API_KEY "Group3" // API Key xác thực
#define AI_HTTP_POLL_MS 1000 // Khoảng chờ giữa hai lần polling (ms)
#define AI_HTTP_CONNECT_MS 2000 // Timeout kết nối HTTP (ms)
#define AI_HTTP_READ_MS 3000 // Timeout đọc dữ liệu HTTP (ms)
#define AI_DATA_STALE_MS 4000 // Thời gian dữ liệu AI còn được xem là mới (ms)
#define AI_FAIL_STOP_MS 6000 // Quá thời gian này không có AI hợp lệ thì dừng AUTO (ms)

// GPIO ESP32
#define PIN_FOOD_TRIG 25 // Chân TRIG cảm biến thức ăn
#define PIN_FOOD_ECHO 26 // Chân ECHO cảm biến thức ăn
#define PIN_WATER_TRIG 23 // Chân TRIG cảm biến nước
#define PIN_WATER_ECHO 22 // Chân ECHO cảm biến nước
#define PIN_DIRTY 34 // Chân ADC cảm biến độ đục
#define PIN_FEED_BTN 32 // Nút nhấn cho ăn
#define PIN_WATER_BTN 33 // Nút nhấn thay nước
#define PIN_SERVO 27 // Chân điều khiển Servo
#define PIN_DIRTY_LED 14 // LED báo nước bẩn
#define PIN_BUZZER 13 // Còi cảnh báo
#define PIN_DRAIN 17 // Relay bơm xả nước
#define PIN_FILL 16 // Relay bơm cấp nước
#define PIN_SDA 21 // Chân SDA giao tiếp I2C
#define PIN_SCL 19 // Chân SCL giao tiếp I2C

// Relay
#define RELAY_ON HIGH // Mức bật Relay
#define RELAY_OFF LOW // Mức tắt Relay

// NGUONG CAM BIEN / TIMEOUT
#define FOOD_FULL_CM 8.0 // Khoảng cách khi thức ăn đầy (cm)
#define FOOD_EMPTY_CM 400.0 // Khoảng cách khi thức ăn gần hết (cm)
#define WATER_FULL_CM 10.0 // Khoảng cách khi nước đầy (cm)
#define WATER_EMPTY_CM 400.0 // Khoảng cách khi nước đầy (cm)
#define PUMP_TIMEOUT_MS 90000 // Thời gian bơm tối đa (ms)
#define AUTO_TIMEOUT_MS 90000 // Thời gian chạy AUTO tối đa (ms)
#define SENSOR_STALE_MS 1500 // Thời gian dữ liệu cảm biến còn mới (ms)
#define WATER_CONFIRM_SAMPLES 3 // Số mẫu liên tiếp để xác nhận mực nước
#define WATER_PAUSE_MS 500 // Thời gian nghỉ giữa các lần xử lý nước (ms)
#define DIRTY_ADC_100 2703.0f // Giá trị ADC tương ứng độ bẩn 100%

// GIA TRI THRESHOLD MAC DINH
#define DEFAULT_DIRTY_THRESHOLD 70 // Ngưỡng nước bẩn (%)
#define DEFAULT_WEAK_SECONDS 6 // Thời gian WEAK liên tục để dừng AUTO (giây)
#define DEFAULT_MAX_FOOD_DROP 30 // Lượng thức ăn tối đa được giảm trong AUTO (%)
#define DEFAULT_MANUAL_PWM 65 // PWM Servo mặc định khi điều khiển thủ công (%)

// TASK FREERTOS
#define SENSOR_TICK_MS 20 // Chu kỳ chạy Task Sensor (ms)
#define SENSOR_READ_MS 200 // Khoảng cách giữa hai lần đọc cảm biến (ms)
#define DEBUG_TICK_MS 5000
#define FEED_TICK_MS 40 // Chu kỳ chạy Task Feeding (ms)
#define WATER_TICK_MS 50 // Chu kỳ chạy Task Water (ms)
#define LCD_TICK_MS 500 // Chu kỳ cập nhật LCD (ms)

// PRIORITY / CORE / STACK TASK
#define TASK_CONTROL_CORE 1 
#define TASK_NETWORK_CORE 0 
#define TASK_WATER_PRIORITY 4 
#define TASK_SENSOR_PRIORITY 3 
#define TASK_FEED_PRIORITY 2 
#define TASK_WEB_PRIORITY 2 
#define TASK_HTTP_PRIORITY 1 
#define TASK_WATER_STACK 4096 
#define TASK_SENSOR_STACK 4096 
#define TASK_FEED_STACK 4096 
#define TASK_WEB_STACK 12288 
#define TASK_HTTP_STACK 10240 

extern std::atomic<int> DirtyThreshold; // Ngưỡng độ bẩn nước (%)
extern std::atomic<int> WeakSeconds; // Thời gian WEAK liên tục để dừng AUTO (giây)
extern std::atomic<int> MaxFoodDropPct; // Giới hạn lượng thức ăn giảm trong AUTO (%)
extern std::atomic<int> ManualPWM; // PWM Servo khi điều khiển thủ công (%)
extern std::atomic<int> WATER_LOW_PCT;// Khoảng cách khi nước thấp (%)
extern std::atomic<int> FOOD_LOW_PCT; // Ngưỡng thức ăn thấp (%)
extern std::atomic<int> WATER_HIGH_PCT;// Khoảng cách khi nước thấp (%)
extern std::atomic<int> FOOD_HIGH_PCT;