#pragma once
#include "Du_Lieu.h"

void InitSensors();
void ReadSensors();
SensorData GetSensors();
bool ValidSample(const SensorData &s);
float ToPercent(float cm, float fullCm, float emptyCm);
void Task_Sensor(void *pv);
