#ifndef __APP_XL9555_H__
#define __APP_XL9555_H__

#include "drv_xl9555.h"
#include "esp_err.h"

typedef struct {
    uint8_t xl9555_ap_int;
    uint8_t xl9555_qma_int;
    uint8_t xl9555_beep;
    uint8_t xl9555_key1;
    uint8_t xl9555_key0;
    uint8_t xl9555_spk_en;
    uint8_t xl9555_ctp_rst;
    uint8_t xl9555_lcd_bl;
    uint8_t xl9555_led_r;
    uint8_t xl9555_ctp_int;
    uint8_t xl9555_io1_2;
    uint8_t xl9555_io1_3;
    uint8_t xl9555_io1_4;
    uint8_t xl9555_io1_5;
    uint8_t xl9555_io1_6;
    uint8_t xl9555_io1_7;
}xl9555_pin_val;

typedef enum {
    APP_XL9555_EVT_NONE = 0,
    APP_XL9555_EVT_KEY,       // KEY0 / KEY1 变化
    APP_XL9555_EVT_AP_INT,    // AP_INT 变化
    APP_XL9555_EVT_QMA_INT,   // QMA_INT 变化
    APP_XL9555_EVT_CTP_INT,   // CTP_INT 变化
    APP_XL9555_EVT_IO,        // 扩展 IO 变化
} App_Xl9555_Event_e;

void App_XL9555_Init(void);
void App_XL9555_Set_Val(XL9555_Port_e port, uint8_t val);
uint8_t App_XL9555_Get_Val(XL9555_Port_e port);
esp_err_t App_XL9555_Get_All_Val(void);
const xl9555_pin_val *App_XL9555_Get_Last_Pin_Val(void);

/**
 * @brief  读取 XL9555 输入端口变化并归类为事件
 * @return 事件类型（当前按优先级返回单个事件）
 */
App_Xl9555_Event_e App_XL9555_Get_Int_Event(void);

#endif