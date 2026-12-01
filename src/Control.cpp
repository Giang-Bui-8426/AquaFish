#include "Control.h"
#include "Sensors.h"
#include "HttpAI.h"
#include <ESP32Servo.h>
#include <math.h>

static Servo FeedServo;

// get trang thái hiện tai của system , output : state system current
SystemState GetState() {
  SystemState result;
  if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
    result = State;
    xSemaphoreGive(StateMutex);
  }
  return result;
}
// set % open servo
void SetServo(uint8_t pct) {
  pct = constrain(pct, 0, 100);
  FeedServo.write(map(pct, 0, 100, 0, 180));
  if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
    State.servoPct = pct; // câp nhật % open servo state 
    xSemaphoreGive(StateMutex);
  }
}
// control bom thay nuoc , bât 1 trong 2
void SetPumps(bool drain, bool fill) {
  // Tranh 2 motor bat cung luc
  if (drain && fill) { drain = false; fill = false; }
  digitalWrite(PIN_DRAIN, RELAY_OFF);
  digitalWrite(PIN_FILL, RELAY_OFF);

  if (drain) digitalWrite(PIN_DRAIN, RELAY_ON);
  if (fill)  digitalWrite(PIN_FILL, RELAY_ON);
}

// Bắt đầu cho ăn , output tra ve True nếu ktr và set state thành công
// NotifyGive task Http if auto
bool StartFeeding(FeedMode mode) {
  bool allowed = false; // true nếu cho ăn ở chế độ auto
  SensorData s = GetSensors();
  if (ToPercent(s.foodCm, FOOD_FULL_CM, FOOD_EMPTY_CM) <= FOOD_LOW_PCT) {
    return allowed;
  }
  if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
    if (State.feed == FeedMode::IDLE && State.water == WaterMode::IDLE) {
      State.feed = mode;
      State.ai = AILevel::NONE;
      State.confidence = 0;
      if (mode == FeedMode::AUTO) {
        ++State.aiSession;
      }
      allowed = true;
    }
    xSemaphoreGive(StateMutex);
  }
  if (allowed && mode == FeedMode::AUTO && HttpAIHandle) {
    xTaskNotifyGive(HttpAIHandle);
  }
  return allowed;
}
// bắt đầu thay nước  , True nếu set thành công
bool StartWater(WaterMode initialMode = WaterMode::DRAIN) {
  bool allowed = false;
  if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
    if (State.water == WaterMode::IDLE && State.feed == FeedMode::IDLE) {
      State.water = initialMode;
      allowed = true;
    }
    xSemaphoreGive(StateMutex);
  }
  return allowed;
}
// cập nhật erroo cho State
void SetFault(Fault fault) {
  if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
    State.fault = fault;
    xSemaphoreGive(StateMutex);
  }
}
// End feed
void EndFeeding() {
  SetServo(0);
  if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
    State.feed = FeedMode::IDLE;
    State.ai = AILevel::NONE;
    State.confidence = 0;
    xSemaphoreGive(StateMutex);
  }
}

// Goi khi ket thuc AUTO (tu dong, nhan lan 2 hoac STOP)
void FinishFeeding(float startCm) {
  // neu cho ăn ở chế độ auto thì gữi lên dashboard
  if (GetState().feed == FeedMode::AUTO) {
    SensorData s = GetSensors();
    if (ValidSample(s) && isfinite(startCm) && isfinite(s.foodCm)) {
      uint16_t session = 0;
      if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
        session = ++State.feedCount;
        xSemaphoreGive(StateMutex);
      }
      if (session) {
        MealReport report{session, startCm, s.foodCm};
        if (xQueueSend(MealQueue, &report, 0) != pdTRUE) {
          MealReport old;
          xQueueReceive(MealQueue, &old, 0);
          xQueueSend(MealQueue, &report, 0);
        }
        Serial.printf("FEED AUTO END #%u; used=%.2f cm\n", session,
                      fmaxf(0.0f, s.foodCm - startCm));
      }
    }
  }
  EndFeeding();
}
// cập nhật mode xả nước lên state
void SetWaterMode(WaterMode mode) {
  if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
    State.water = mode;
    xSemaphoreGive(StateMutex);
  }
}
// kết thúc thay nước
void EndWater(bool completed) {
  SetPumps(false, false);
  if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
    if (completed && State.water == WaterMode::FILL) ++State.waterCount;
    State.water = WaterMode::IDLE;
    xSemaphoreGive(StateMutex);
  }
}

// priority 2, core 1
void Task_Feeding(void*) {
  uint32_t startedAt = 0, weakAt = 0, lastGoodAI = 0;
  float startCm = NAN;
  uint32_t checkWeak = 0;
  for (;;) {
    FeedMode mode = GetState().feed;
    uint32_t events = 0;
    // khi ở chế độ idle thì chờ loop , chế độ khác thì chỉ delay n giây
    xTaskNotifyWait(0, UINT32_MAX, &events,
                    mode == FeedMode::IDLE ? portMAX_DELAY : pdMS_TO_TICKS(FEED_TICK_MS));

    if (events & CMD_STOP) { FinishFeeding(startCm); continue; }
    mode = GetState().feed;
    // tắt ăn khi manual
    if (events & CMD_OFF) {
      if (mode == FeedMode::MANUAL) FinishFeeding(startCm);
    }
    if (events & (CMD_BUTTON | CMD_AUTO)) {
      mode = GetState().feed;
      if (mode == FeedMode::AUTO) { // mode = auto đồng nghĩa lần nhấn này là tắt
        FinishFeeding(startCm);
      } else if (mode == FeedMode::IDLE) { // if button+ auto + mode = idle
        SensorData s = GetSensors();
        if (ValidSample(s) && isfinite(s.foodCm) &&
            ToPercent(s.foodCm, FOOD_FULL_CM, FOOD_EMPTY_CM) > FOOD_LOW_PCT.load() &&
            StartFeeding(FeedMode::AUTO)) {

          startedAt = millis(); weakAt = 0; lastGoodAI = 0; startCm = s.foodCm;
          SetServo(0);  // Cho AI tra lo
          Serial.println("FEED AUTO START");
        }
      }
    }
    // button bật manual
    if ((events & CMD_ON) && !(events & CMD_OFF)) {
      if (mode == FeedMode::AUTO) {
        FinishFeeding(startCm);
      }
      if (GetState().feed == FeedMode::IDLE &&
      StartFeeding(FeedMode::MANUAL)) {

        SetServo(ManualPWM.load());
        Serial.println("FEED MANUAL START");
      }
    }

    mode = GetState().feed;
    if (mode == FeedMode::IDLE) continue;
    SensorData s = GetSensors();
    // kiểm tra lỗi
    if (!ValidSample(s) || !isfinite(s.foodCm)) {
      SetFault(Fault::FOOD_SENSOR);
      FinishFeeding(startCm);
      continue;
    }
    // nếu đồ ăn trong thung thấp thì tự tắt
    if (ToPercent(s.foodCm, FOOD_FULL_CM, FOOD_EMPTY_CM) <= FOOD_LOW_PCT.load()) {
      FinishFeeding(startCm);
      continue;
    }

    if (mode == FeedMode::MANUAL) {
      SetServo(ManualPWM.load());
      continue;  // MANUAL khong bi AI/WEAK tu dong ket thuc.
    }

    uint32_t now = millis();
    SystemState current = GetState();
    AIData ai = GetAI();
    // check data tu AI có mới k
    bool fresh = ai.session == current.aiSession && ai.receivedAt != 0 &&
                 ai.receivedAt >= startedAt &&
                 now - ai.receivedAt <= AI_DATA_STALE_MS;
    if (fresh) {
      lastGoodAI = ai.receivedAt;
      SetServo(ai.servoPct);  // % PWM do Python/Fuzzy quyet dinh.
    } else {
      SetServo(0);           // Mat du lieu AI => dong cua cho an ngay.
      weakAt = 0;
    }
    if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
      State.ai = fresh ? ai.level : AILevel::NONE;
      State.confidence = fresh ? ai.confidence : 0;
      xSemaphoreGive(StateMutex);
    }
    // data AI k mới và vượt thời chờ dữ liệu AI cho phép thì dừng 
    if (!fresh && now - (lastGoodAI ? lastGoodAI : startedAt) >= AI_FAIL_STOP_MS){
      SetFault(Fault::AI_TIMEOUT);
      FinishFeeding(startCm);
      Serial.println("FEED AUTO STOP: AI timeout");
      continue;
    }
  // nếu AI gữi WEAK với 70% confi thì set weakAt = time current
    if (fresh && ai.level == AILevel::WEAK && ai.confidence >= 70) {
      if (!weakAt){
        checkWeak = now;
        weakAt = now;
      }
      else {
        if (now - checkWeak > 1000){
          Serial.printf("WEAK TIMER | %lu / %u giay | Confidence=%u%%\n",(unsigned long)((now - weakAt) / 1000U),
          (unsigned)WeakSeconds.load(),(unsigned)ai.confidence);
          checkWeak = now;
        }
      }
    } else weakAt = 0;

    bool weakDone = weakAt && now - weakAt >= (uint32_t)WeakSeconds.load() * 1000;
    if (weakDone){Serial.println("FEED AUTO STOP: Weak timeout");}
    bool maxFood = s.foodCm - startCm >= (FOOD_EMPTY_CM - FOOD_FULL_CM) * MaxFoodDropPct.load() / 100.0f;
    if (maxFood){Serial.println("FEED AUTO STOP: Max FoodFeed");}
    bool timeout = now - startedAt >= AUTO_TIMEOUT_MS; ; //vượt timeout 1 lần đọc , điều khiển AI
    if (timeout){Serial.println("FEED AUTO STOP: AUTO FooodFeed Timeout");}
    if (weakDone || maxFood || timeout) FinishFeeding(startCm);
  }
}

// priority 4, core 1
void Task_Water(void*) {
  uint32_t stageAt = 0, lastSample = 0; // thời điểm bắt đầu thay ,
  uint8_t validCount = 0; // số mẫu đạt ngưỡng
  for (;;) {
    WaterMode mode = GetState().water;
    uint32_t events = 0;
    xTaskNotifyWait(0, UINT32_MAX, &events,
                    mode == WaterMode::IDLE ? portMAX_DELAY : pdMS_TO_TICKS(WATER_TICK_MS));

    if (events & CMD_STOP) {
      EndWater(false);
      SetFault(Fault::NONE);  // STOP/RESET cho phep khoi dong lai sau khi kiem tra.
      continue;
    }
    if ((events & CMD_OFF) || ((events & CMD_BUTTON) && mode != WaterMode::IDLE)) {
      EndWater(false);
      continue;
    }
    if ((events & (CMD_ON | CMD_BUTTON)) && mode == WaterMode::IDLE) {
      SystemState current = GetState();
      // Neu dang cho an/da co loi: tu choi lenh, khong gan loi cam bien gia.
      if (current.feed == FeedMode::IDLE) {
        SensorData s = GetSensors();
        if (!ValidSample(s) || !isfinite(s.waterCm)) {
          SetFault(Fault::WATER_SENSOR);
        } else if (ToPercent(s.waterCm, WATER_FULL_CM,WATER_EMPTY_CM) <=  WATER_LOW_PCT.load()) {
          SetFault(Fault::BAD_START);
        } else if (StartWater()){
          SetPumps(true, false);
          stageAt = millis(); lastSample = s.sampledAt; validCount = 0;
          Serial.println("WATER DRAIN START");
        }
      }
    }
    if((events & CMD_RELIEF) && mode == WaterMode::IDLE){
      if (GetState().feed == FeedMode::IDLE){
        if (StartWater(WaterMode::RELIEF)){
          SetPumps(true, false);
          Serial.println("WATER RELIEF START");
        }
      }
    }

    mode = GetState().water;
    if (mode == WaterMode::IDLE) continue;
    SensorData s = GetSensors();
    if (!ValidSample(s) || !isfinite(s.waterCm)) {
      SetFault(Fault::WATER_SENSOR);
      EndWater(false);
      Serial.println("WATER STOP: invalid sensor");
      continue;
    }

    uint32_t now = millis();
    if (mode == WaterMode::DRAIN) {
        lastSample = s.sampledAt;
        validCount = ToPercent(s.waterCm, WATER_FULL_CM,WATER_EMPTY_CM) <=  WATER_LOW_PCT.load();
        if (validCount || now - stageAt >= PUMP_TIMEOUT_MS ) {
          SetPumps(false, false);
          SetWaterMode(WaterMode::PAUSE);
          stageAt = now;
          Serial.println("WATER DRAIN DONE -> PAUSE");
        }
      }
    else if (mode == WaterMode::PAUSE) {
      if (now - stageAt >= WATER_PAUSE_MS) {
        SetPumps(false, true);
        SetWaterMode(WaterMode::FILL);
        stageAt = now; validCount = 0; lastSample = s.sampledAt;
        Serial.println("WATER FILL START");
      }
    } else if (mode == WaterMode::FILL) {
        lastSample = s.sampledAt;
        validCount = ToPercent(s.waterCm, WATER_FULL_CM,WATER_EMPTY_CM) >= WATER_HIGH_PCT.load();
        if (validCount|| now - stageAt >= PUMP_TIMEOUT_MS) {
          EndWater(true);
          Serial.println("WATER CHANGE COMPLETED");
        }
      }
      else if (mode == WaterMode::RELIEF){
        if ((int)lroundf(ToPercent(s.waterCm, WATER_FULL_CM, WATER_EMPTY_CM)) <= WATER_HIGH_PCT.load()){
          EndWater(false);
          Serial.println("WATER RELIEF COMPLETED");
        }
      }
    }
  }

void InitActuators() {
  pinMode(PIN_DRAIN, OUTPUT);
  pinMode(PIN_FILL, OUTPUT);
  pinMode(PIN_FEED_BTN, INPUT_PULLUP);
  pinMode(PIN_WATER_BTN, INPUT_PULLUP);
  digitalWrite(PIN_DRAIN, RELAY_OFF);
  digitalWrite(PIN_FILL, RELAY_OFF);
  SetPumps(false, false);
  FeedServo.setPeriodHertz(50);
  FeedServo.attach(PIN_SERVO, 500, 2400);
  SetServo(0);
}
