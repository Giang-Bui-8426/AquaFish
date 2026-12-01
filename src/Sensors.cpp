#include "Sensors.h"
#include "Control.h"  // Doc trang thai servo de hien thi LCD.
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <math.h>
#include <string.h>

static LiquidCrystal_I2C Lcd(0x27, 20, 4);


#define BUTTON_DEBOUNCE_MS 150

void IRAM_ATTR OnFeedButton() {
  static TickType_t lastTick = 0;
  TickType_t now = xTaskGetTickCountFromISR();
  if (now - lastTick < pdMS_TO_TICKS(BUTTON_DEBOUNCE_MS))
    return;
  lastTick = now;
  if (FeedHandle != NULL) {
    BaseType_t wake = pdFALSE;
    xTaskNotifyFromISR(FeedHandle, CMD_BUTTON, eSetBits, &wake);
    if (wake == pdTRUE)
      portYIELD_FROM_ISR();
  }
}

void IRAM_ATTR OnWaterButton() {
  static TickType_t lastTick = 0;
  TickType_t now = xTaskGetTickCountFromISR();
  if (now - lastTick < pdMS_TO_TICKS(BUTTON_DEBOUNCE_MS))
    return;
  lastTick = now;
  if (WaterHandle != NULL) {
    BaseType_t wake = pdFALSE;
    xTaskNotifyFromISR(WaterHandle, CMD_BUTTON, eSetBits, &wake);
    if (wake == pdTRUE)
      portYIELD_FROM_ISR();
  }
}

// output : các thông tin sensors
SensorData GetSensors() {
  SensorData result;
  if (xSemaphoreTake(SensorMutex, portMAX_DELAY) == pdTRUE) {
    result = Sensors;
    xSemaphoreGive(SensorMutex);
  }
  return result;
}
// đổi khoảng cách SR04 sáng %
float ToPercent(float cm, float fullCm, float emptyCm) {
  return constrain((emptyCm - cm) * 100.0f / (emptyCm - fullCm), 0.0f, 100.0f);
}
// false neu lần lấy mẫu gần nhất đã cũ
bool ValidSample(const SensorData &s) {
  return s.sampledAt && millis() - s.sampledAt <= SENSOR_STALE_MS;
}
// đọc SR04
float MeasureCm(uint8_t trig, uint8_t echo) {
  digitalWrite(trig, LOW);
  delayMicroseconds(2);
  digitalWrite(trig, HIGH);
  delayMicroseconds(10);
  digitalWrite(trig, LOW);
  uint32_t us = pulseIn(echo, HIGH, 25000UL);
  if (!us) return NAN;
  float cm = us / 58.0f;
  return (cm >= 2.0f && cm <= 400.0f) ? cm : NAN;
}

void ReadSensors() {
  SensorData data;
  data.foodCm = MeasureCm(PIN_FOOD_TRIG, PIN_FOOD_ECHO);
  data.waterCm = MeasureCm(PIN_WATER_TRIG, PIN_WATER_ECHO);
  data.dirtyPct = constrain(analogRead(PIN_DIRTY) * 100.0 / DIRTY_ADC_100, 0.0, 100.0);
  data.sampledAt = millis();
  if (xSemaphoreTake(SensorMutex, portMAX_DELAY) == pdTRUE) {
    Sensors = data;
    xSemaphoreGive(SensorMutex);
  }
}

// Chong doi nut: chi phat su kien tai thoi diem vua NHAN xuong.

void InitSensors() {
  pinMode(PIN_FOOD_TRIG, OUTPUT);
  pinMode(PIN_FOOD_ECHO, INPUT);
  pinMode(PIN_WATER_TRIG, OUTPUT);
  pinMode(PIN_WATER_ECHO, INPUT);
  pinMode(PIN_DIRTY, INPUT);
  pinMode(PIN_DIRTY_LED, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_DIRTY_LED, LOW);
  noTone(PIN_BUZZER);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_DIRTY, ADC_11db);

  attachInterrupt(digitalPinToInterrupt(PIN_FEED_BTN),OnFeedButton, FALLING);

  attachInterrupt(digitalPinToInterrupt(PIN_WATER_BTN),OnWaterButton, FALLING);

  Wire.begin(PIN_SDA, PIN_SCL);
  Lcd.init();
  Lcd.backlight();
  Lcd.clear();
  Lcd.setCursor(0, 0);
  Lcd.print("AquaFeed");
}

// priority 3, core 1
void Task_Sensor(void*) {
  float foodLast,waterLast,dirtyLast;
  uint32_t lastMeasure = 0, lastLcd = 0, lastDebug = 0;
  bool buzzerOn = false;
  for (;;) {
    uint32_t now = millis();
    if (now - lastMeasure >= SENSOR_READ_MS) {
      lastMeasure = now;
      ReadSensors();
      SensorData s = GetSensors();
      // kiểm tra đã bẩn và mức đồ ăn còn lại đã hết chưa
      bool dirty = isfinite(s.dirtyPct) && s.dirtyPct >= DirtyThreshold.load();
      bool lowFood = isfinite(s.foodCm) && ToPercent(s.foodCm, FOOD_FULL_CM, FOOD_EMPTY_CM) <= FOOD_LOW_PCT.load();
      digitalWrite(PIN_DIRTY_LED, dirty ? HIGH : LOW);
      if (dirty && State.water == WaterMode::IDLE){
        xTaskNotify(WaterHandle,CMD_BUTTON, eSetBits);
      }
      if (lowFood != buzzerOn) {
        buzzerOn = lowFood;
        if (lowFood) tone(PIN_BUZZER, 1800);
        else noTone(PIN_BUZZER);
      }
      if (ToPercent(s.waterCm, WATER_FULL_CM, WATER_EMPTY_CM) > WATER_HIGH_PCT.load() &&GetState().water == WaterMode::IDLE) {
        xTaskNotify(WaterHandle, CMD_RELIEF, eSetBits);
      }
    }
    // hiển thi LCD
    SensorData s = GetSensors();
    if (now - lastLcd >= LCD_TICK_MS) {
      lastLcd = now;
      SystemState st = GetState();
      char food[4], dirty[4], water[4], line[21];
      if (isfinite(s.foodCm)) snprintf(food, sizeof(food), "%3d", (int)lroundf(ToPercent(s.foodCm, FOOD_FULL_CM, FOOD_EMPTY_CM)));
      else strcpy(food, "---");
      if (isfinite(s.dirtyPct)) snprintf(dirty, sizeof(dirty), "%3d", (int)lroundf(s.dirtyPct));
      else strcpy(dirty, "---");
      if (isfinite(s.waterCm)) snprintf(water, sizeof(water), "%3d", (int)lroundf(ToPercent(s.waterCm, WATER_FULL_CM, WATER_EMPTY_CM)));
      else strcpy(water, "---");
      snprintf(line, sizeof(line), "Dirty Level%s%% ", dirty);
      Lcd.setCursor(0, 0); Lcd.print(line);
      snprintf(line, sizeof(line), "Servo Level%3u%%", (unsigned)st.servoPct);
      Lcd.setCursor(0, 1); Lcd.print(line);
      snprintf(line, sizeof(line), "Food Capacity%s%%  ", food);
      Lcd.setCursor(0, 2); Lcd.print(line);
      snprintf(line, sizeof(line), "Water level%s%% ", water);
      Lcd.setCursor(0, 3); Lcd.print(line);
    }
    bool tmp = (foodLast == s.foodCm && waterLast == s.waterCm && dirtyLast == s.dirtyPct );
    if (now - lastDebug >= DEBUG_TICK_MS && !tmp) {
      foodLast = s.foodCm;
      waterLast = s.waterCm;
      dirtyLast = s.dirtyPct;
      lastDebug = now;
      SensorData s = GetSensors();
      //Serial.printf("SENSOR | Food=%.1fcm Water=%.1fcm Dirty=%.1f%%\n", s.foodCm, s.waterCm, s.dirtyPct);
    }
    vTaskDelay(pdMS_TO_TICKS(SENSOR_TICK_MS));
  }
}

