
#include "wokwi-api.h"
#include <stdlib.h>

// Du lieu cua cam bien
typedef struct {
  pin_t Chan_AO;
  pin_t Chan_DO;
  uint32_t Do_Ban;
} chip_state_t;

// Cap nhat gia tri cam bien
void Cap_Nhat(void *Du_Lieu) {
  chip_state_t *Cam_Bien = (chip_state_t *)Du_Lieu;

  int Gia_Tri = attr_read(Cam_Bien->Do_Ban);
  if (Gia_Tri > 100) Gia_Tri = 100;

  // Chuyen do ban 0-100% thanh 0-3.3V
  float Dien_Ap = Gia_Tri * 3.3f / 100.0f;

  pin_dac_write(Cam_Bien->Chan_AO, Dien_Ap);

  // DO bat khi do ban >= 70%
  pin_write(Cam_Bien->Chan_DO,
            Gia_Tri >= 70 ? HIGH : LOW);
}

void chip_init(void) {
  chip_state_t *Cam_Bien = malloc(sizeof(chip_state_t));
  if (!Cam_Bien) return;

  // Khoi tao chan
  Cam_Bien->Chan_AO = pin_init("AO", ANALOG);
  Cam_Bien->Chan_DO = pin_init("DO", OUTPUT);

  // Do ban ban dau: 20%
  Cam_Bien->Do_Ban = attr_init("doBan", 20);

  // Cap nhat moi 100ms
  timer_config_t Lich = {
    .callback = Cap_Nhat,
    .user_data = Cam_Bien
  };

  timer_t Bo_Dem = timer_init(&Lich);
  timer_start(Bo_Dem, 100000, true);

  Cap_Nhat(Cam_Bien);
}
