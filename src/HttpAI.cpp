#include "HttpAI.h"
#include "Control.h"  // GetState()
#include <WiFi.h>
#include <esp_system.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <string.h>

AIData GetAI() {
  AIData result;
  if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
    result = LatestAI;
    xSemaphoreGive(StateMutex);
  }
  return result;
}

static AILevel ParseLevel(const char *level) {
  if (!strcmp(level, "STRONG")) return AILevel::STRONG;
  if (!strcmp(level, "MEDIUM")) return AILevel::MEDIUM;
  if (!strcmp(level, "WEAK"))   return AILevel::WEAK;
  return AILevel::NONE;
}
// false if lấy mẫu không thành công
bool FetchAI(uint32_t session) {
  if (!session || WiFi.status() != WL_CONNECTED) return false;
  // config http
  // Phan biet ESP32 khoi dong lai va session trung so cu.
  static const uint32_t bootId = esp_random();
  String url = String(AI_HTTP_URL) + "?session=" + String(session);
  HTTPClient http;
  WiFiClient client; // TCP
  if (!BeginHTTP(http,client, url,AI_HTTP_CONNECT_MS, AI_HTTP_READ_MS)) return false;
  bool ok = false;
  int status = http.GET();

  if (status < 0) {
    Serial.printf("HTTP ERROR: %s\n",http.errorToString(status).c_str());
  }
  else if (status != HTTP_CODE_OK) {
    Serial.printf("HTTP ERROR: %s\n",http.errorToString(status).c_str());
    if (status > 0) {
      Serial.println(http.getString());
    }
  }
  else{
    StaticJsonDocument<256> json;
    // phân tích json để ghi đúng định dạng vào json , error = 0 nếu thành công
    DeserializationError error = deserializeJson(json, http.getStream());
    if (error) {
      Serial.printf("JSON ERROR: %s\n", error.c_str());} 
    else {
      uint32_t responseSession = json["session"].as<uint32_t>();
      float confidence = json["confidence"].as<float>();
      int servoPct = json["servo_pct"].as<int>();
      const char* levelText = json["level"].as<const char*>();
      AILevel level = ParseLevel(levelText ? levelText : "");
      if (json["session"].is<uint32_t>() && json["confidence"].is<float>() &&
          json["servo_pct"].is<int>() && responseSession == session && level != AILevel::NONE &&
          confidence >= 0 && confidence <= 100 &&
          servoPct >= 0 && servoPct <= 100) {
        AIData result;
        result.level = level;
        result.confidence = (uint8_t)lroundf(confidence);
        result.servoPct = servoPct;
        result.session = session;
        result.receivedAt = millis();
       Serial.printf(
        "AI RESULT | Session=%lu | Level=%s | Confidence=%.0f%% | Servo=%d%%\n",
        (unsigned long)responseSession,levelText ? levelText : "NONE",confidence,servoPct); 
        // Chi nhan du lieu neu van o dung phien AUTO
        if (xSemaphoreTake(StateMutex, portMAX_DELAY) == pdTRUE) {
          if (State.feed == FeedMode::AUTO && State.aiSession == session) {
            LatestAI = result;
            ok = true;
          }
          xSemaphoreGive(StateMutex);
        }
      }
    }
  }
  http.end();
  return ok;
}

// HTTP AI (priority 1, core 0) 
void Task_HttpAI(void*) {
  uint32_t lastErrorLog = 0; // time lỗi gần nhất
  for (;;) {
    // chỉ lấy mẫu khi được gọi ( khi hoạt động ở auto feed)
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    for (;;) {
      SystemState st = GetState();
      if (st.feed != FeedMode::AUTO) break;
      // Thuc hien lấy mẫu
      uint32_t start = millis();
      bool ok = FetchAI(st.aiSession);
      Serial.printf("HTTP AI: time get request, %lu ms, ok=%d\n",(unsigned long)(millis() - start),ok);
      
      if (!ok && millis() - lastErrorLog >= 3000) {
        lastErrorLog = millis();
        Serial.println("HTTP AI: khong co du doan hop le");
      }
      // tới mới lấy mẫu tiếp lần 
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(AI_HTTP_POLL_MS));
    }
  }
}
