#pragma once
#include "Du_Lieu.h"
#include <HTTPClient.h>

bool FetchAI(uint32_t session);

AIData GetAI();

void Task_HttpAI(void *pv);

uint32_t HttpBootId();

bool BeginHTTP(HTTPClient& http, NetworkClient& client,
               const String& url, int connectMs, int readMs);
