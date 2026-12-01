#include "HttpIoT.h"
#include "HttpAI.h"
#include "Sensors.h"
#include "Control.h"
#include <WiFi.h>
#include <ArduinoJson.h>
#include <math.h>
#include <atomic>


// Xử lý cmd từ sever để thực hiện task tương ứng
// on - feed thủ công/ thay nước  
// auto - feed auto và stop - tất cả
static bool Command(JsonObject cmd) {
  String name = cmd["name"];
  // check cmd on (cmd của manual_feed hoặc thay nước)
  if (name == "MANUAL_FEED" || name == "WATER") {
    TaskHandle_t task = name == "MANUAL_FEED" ? FeedHandle : WaterHandle;
    return task && xTaskNotify(task, cmd["on"].as<bool>() ? CMD_ON : CMD_OFF,eSetBits) == pdPASS;}
  if (name == "AUTO" || name == "AUTO_STOP")
    return FeedHandle && xTaskNotify(FeedHandle, name == "AUTO" ? CMD_AUTO : CMD_STOP,eSetBits) == pdPASS;
  if (name == "STOP") {
    bool f = FeedHandle && xTaskNotify(FeedHandle, CMD_STOP, eSetBits) == pdPASS;
    bool w = WaterHandle && xTaskNotify(WaterHandle, CMD_STOP, eSetBits) == pdPASS;
    return f && w;
  }
  return false;
}

// Update 8 param config system // input : json from request 
static bool ApplySettings(JsonObject cfg) {
  if (cfg.size() != 8) return false;

  auto read = [&](const char* key) {
    return cfg[key].is<int>() ? cfg[key].as<int>() : -1;};

  int dirty = read("DirtyThreshold"), weak = read("WeakSeconds");
  int drop = read("MaxFoodDropPct"), pwm = read("ManualPWM");
  int wl = read("WATER_LOW_PCT"), wh = read("WATER_HIGH_PCT");
  int fl = read("FOOD_LOW_PCT"), fh = read("FOOD_HIGH_PCT");
  if (dirty < 1 || dirty > 100 || weak < 1 || weak > 30 ||
      drop < 1 || drop > 50 || pwm < 0 || pwm > 100 ||
      wl < 0 || wh > 100 || wl >= wh || fl < 0 || fh > 100 || fl >= fh)
    return false;
  // update
  DirtyThreshold.store(dirty);
  WeakSeconds.store(weak);
  MaxFoodDropPct.store(drop);
  ManualPWM.store(pwm);
  WATER_HIGH_PCT.store(wh); WATER_LOW_PCT.store(wl);
  WATER_LOW_PCT.store(wl); WATER_HIGH_PCT.store(wh);
  FOOD_HIGH_PCT.store(fh); FOOD_LOW_PCT.store(fl);
  FOOD_LOW_PCT.store(fl); FOOD_HIGH_PCT.store(fh);
  return true;
}

// Send Request && receive respond from Sever
static void SyncIoT(String& lastId, bool& lastOk) {
  SensorData s = GetSensors();
  SystemState st = GetState();
  MealReport meal;
  bool fresh = ValidSample(s);
  DynamicJsonDocument doc(4096);
  doc["ack"] = lastId;
  doc["ackOk"] = lastOk;
  doc["foodPct"] = nullptr;
  doc["waterPct"] = nullptr;
  doc["dirtyPct"] = nullptr;
  if (fresh){
    doc["foodPct"] = ToPercent(s.foodCm, FOOD_FULL_CM, FOOD_EMPTY_CM);
    doc["waterPct"] = ToPercent(s.waterCm, WATER_FULL_CM, WATER_EMPTY_CM);
    doc["dirtyPct"] = s.dirtyPct;}
  // Gui enum dang so
  doc["feed"] = (int)st.feed;
  doc["water"] = (int)st.water;
  doc["fault"] = (int)st.fault;
  doc["ai"] = (int)st.ai;
  doc["servoPct"] = st.servoPct;
  doc["confidence"] = st.confidence;
  doc["feedCount"] = st.feedCount;
  doc["waterCount"] = st.waterCount;
  doc["aiSession"] = st.aiSession;
  if (xQueueReceive(MealQueue, &meal, 0) == pdTRUE){
    doc["meal"] = fmaxf(0.0f, meal.endCm - meal.startCm);}
  else{doc["meal"] = nullptr;}

  if (doc.overflowed()) return;
  String body;
  serializeJson(doc, body);
  // post && nhận 
  WiFiClient client;
  HTTPClient http;
  if (!BeginHTTP(http, client, IOT_HTTP_URL, IOT_HTTP_CONNECT_MS, IOT_HTTP_READ_MS))
    return;
  http.addHeader("Content-Type", "application/json");
  int status = http.POST(body);

  // cập nhật setting hoặc thực thi cmd từ respond
  if (status == HTTP_CODE_OK) {
    StaticJsonDocument<1024> response;
    if (!deserializeJson(response, http.getStream())) {
      JsonObject item = response["action"].as<JsonObject>();
      String id = item["id"] | "";
      // Chi thuc hien mot lan; ack lai o request tiep theo.
      bool settingsOk = true;
      bool commandOk = true; 
      if (id.length() == 32 && id != lastId) {
        if (item["settings"]){
          settingsOk = ApplySettings(item["settings"].as<JsonObject>());}
        if (item["cmd"]){
          commandOk = Command(item["cmd"]);}
        lastOk = settingsOk && commandOk;
        lastId = id;
      }
    }
  } else {
    Serial.printf("HTTP IoT: %d\n", status);
  }
  http.end();
}

void Task_WebAPI(void*) {
  String lastId;
  bool lastOk = false;
  for (;;) {
    if (WiFi.status() == WL_CONNECTED) {
      SyncIoT(lastId, lastOk);
    }
    vTaskDelay(pdMS_TO_TICKS(IOT_HTTP_POLL_MS));
  }
}
