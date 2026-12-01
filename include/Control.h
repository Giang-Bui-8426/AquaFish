#pragma once
#include "Du_Lieu.h"

void InitActuators();
SystemState GetState();
void Task_Feeding(void *pv);
void Task_Water(void *pv);
