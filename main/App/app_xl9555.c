#include <stdbool.h>
#include "app_xl9555.h"

static xl9555_pin_val lastPinVal;
static uint8_t s_lastPort0 = 0;
static uint8_t s_lastPort1 = 0;
static bool s_baselineValid = false;

static void app_xl9555_fill_pin_val(uint8_t port0, uint8_t port1)
{
    lastPinVal.xl9555_ap_int  = (port0 >> 0) & 0x01;
    lastPinVal.xl9555_qma_int = (port0 >> 1) & 0x01;
    lastPinVal.xl9555_beep    = (port0 >> 2) & 0x01;
    lastPinVal.xl9555_key1    = (port0 >> 3) & 0x01;
    lastPinVal.xl9555_key0    = (port0 >> 4) & 0x01;
    lastPinVal.xl9555_spk_en  = (port0 >> 5) & 0x01;
    lastPinVal.xl9555_ctp_rst = (port0 >> 6) & 0x01;
    lastPinVal.xl9555_lcd_bl  = (port0 >> 7) & 0x01;

    lastPinVal.xl9555_led_r   = (port1 >> 0) & 0x01;
    lastPinVal.xl9555_ctp_int = (port1 >> 1) & 0x01;
    lastPinVal.xl9555_io1_2   = (port1 >> 2) & 0x01;
    lastPinVal.xl9555_io1_3   = (port1 >> 3) & 0x01;
    lastPinVal.xl9555_io1_4   = (port1 >> 4) & 0x01;
    lastPinVal.xl9555_io1_5   = (port1 >> 5) & 0x01;
    lastPinVal.xl9555_io1_6   = (port1 >> 6) & 0x01;
    lastPinVal.xl9555_io1_7   = (port1 >> 7) & 0x01;
}

void App_XL9555_Init(void)
{
    Drv_XL9555_Init();
}

esp_err_t App_XL9555_Get_All_Val(void)
{
    uint8_t port0 = 0;
    uint8_t port1 = 0;

    esp_err_t ret = Drv_XL9555_Get_Input_Ports(&port0, &port1);
    if (ret != ESP_OK) {
        return ret;
    }

    app_xl9555_fill_pin_val(port0, port1);
    s_lastPort0 = port0;
    s_lastPort1 = port1;
    s_baselineValid = true;

    return ESP_OK;
}

static esp_err_t app_al9555_get_changed_pins(uint16_t *changed)
{
    uint8_t port0 = 0;
    uint8_t port1 = 0;

    esp_err_t ret = Drv_XL9555_Get_Input_Ports(&port0, &port1);
    if (ret != ESP_OK) {
        return ret;
    }

    uint16_t cur = (uint16_t)port0 | ((uint16_t)port1 << 8);
    uint16_t old = (uint16_t)s_lastPort0 | ((uint16_t)s_lastPort1 << 8);
    uint16_t ch = 0;

    if (s_baselineValid) {
        ch = (uint16_t)((cur ^ old) & Drv_XL9555_Get_Input_Mask());
    }

    if (changed != NULL) {
        *changed = ch;
    }

    app_xl9555_fill_pin_val(port0, port1);
    s_lastPort0 = port0;
    s_lastPort1 = port1;
    s_baselineValid = true;

    return ESP_OK;
}

App_Xl9555_Event_e App_XL9555_Get_Int_Event(void)
{
    uint16_t changed = 0;

    if (app_al9555_get_changed_pins(&changed) != ESP_OK) {
        return APP_XL9555_EVT_NONE;
    }


    if (changed & ((1U << XL9555_KEY0) | (1U << XL9555_KEY1))) {
        return APP_XL9555_EVT_KEY;
    }
    if (changed & (1U << XL9555_AP_INT)) {
        return APP_XL9555_EVT_AP_INT;
    }
    if (changed & (1U << XL9555_QMA_INT)) {
        return APP_XL9555_EVT_QMA_INT;
    }
    if (changed & (1U << XL9555_CTP_INT)) {
        return APP_XL9555_EVT_CTP_INT;
    }
    if (changed != 0U) {
        return APP_XL9555_EVT_IO;
    }

    return APP_XL9555_EVT_NONE;
}

void App_XL9555_Set_Val(XL9555_Port_e port, uint8_t val)
{
    Drv_XL9555_Set_Val(port, val);
}

uint8_t App_XL9555_Get_Val(XL9555_Port_e port)
{
    return Drv_XL9555_Get_Val(port);
}

const xl9555_pin_val *App_XL9555_Get_Last_Pin_Val(void)
{
    return &lastPinVal;
}