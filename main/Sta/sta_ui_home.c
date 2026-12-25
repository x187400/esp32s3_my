#include <stdio.h>
#include "drv_lcd.h"
#include "drv_touch.h"
#include "esp_lv_adapter.h"
#include "app_wifi.h"
#include "sta_ui_home.h"

/* 竖屏 (240x320) 静态基础 UI：仅显示色块与文字。 */

static lv_obj_t *s_time_label = NULL;

static Sta_Ui_t staUiStruct = {
    .homePage = {NULL},
    .basePage = NULL,
};

static void sta_ui_set_time_label(const App_Time_t *time)
{
    if (s_time_label == NULL || time == NULL) {
        return;
    }

    char buf[8];
    snprintf(buf, sizeof(buf), "%02u:%02u",
             (unsigned)time->hour, (unsigned)time->minute);
    lv_label_set_text(s_time_label, buf);
}

static void sta_time_update_cb(const App_Time_t *now)
{
    if (now == NULL) {
        return;
    }
    if (esp_lv_adapter_lock(-1) != ESP_OK) {
        return;
    }
    sta_ui_set_time_label(now);
    esp_lv_adapter_unlock();
}

static void sta_home_struct(lv_obj_t * page)
{
    /* 顶部栏容器 */
    lv_obj_t *contant = lv_obj_create(page);
    lv_obj_remove_style_all(contant);
    lv_obj_set_size(contant, UI_HOR_RES, UI_STRUCT_H);
    lv_obj_set_pos(contant, 0, 0);
    lv_obj_set_style_bg_opa(contant, LV_OPA_COVER, 0);   /* 背景不透明（remove_style_all 后必须设，否则看不到颜色） */
    lv_obj_set_style_bg_color(contant, lv_color_hex(0xff0000), 0);   /* 设容器背景色（注意 API） */

    /* 水平布局：两个 text 横向排列（对应 QHBoxLayout） */
    lv_obj_set_flex_flow(contant, LV_FLEX_FLOW_ROW);                 /* 主轴=横向 */
    lv_obj_set_flex_align(contant,
                          LV_FLEX_ALIGN_SPACE_BETWEEN,  /* 主轴两端对齐：第一个靠最左，最后一个靠最右 */
                          LV_FLEX_ALIGN_CENTER,         /* 交叉轴居中 */
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(contant, 8, 0);     /* 左右内边距 */
    // lv_obj_set_style_pad_column(contant, 12, 0); /* 两个 text 之间的间距 */

    /* 第一个 text：time */
    lv_obj_t *l1 = lv_label_create(contant);
    lv_label_set_text(l1, "--:--");
    lv_obj_set_style_text_color(l1, lv_color_hex(0xFFFFFF), 0);
    s_time_label = l1;

    /* 第二个 text：你好（中文需要指定中文字体） */
    lv_obj_t *l2 = lv_label_create(contant);
    lv_label_set_text(l2, "你好");
    lv_obj_set_style_text_font(l2, &lv_font_source_han_sans_sc_16_cjk, 0);
    lv_obj_set_style_text_color(l2, lv_color_hex(0xFFFFFF), 0);

    lv_obj_t *l3 = lv_label_create(contant);
    lv_label_set_text(l3, "我好");
    lv_obj_set_style_text_font(l3, &lv_font_source_han_sans_sc_16_cjk, 0);
    lv_obj_set_style_text_color(l3, lv_color_hex(0xFFFFFF), 0);
}

static void sta_ui_home_content(lv_obj_t *page)
{
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);   /* 背景不透明（remove_style_all 后必须设，否则看不到颜色） */
    lv_obj_set_style_bg_color(page, lv_color_hex(0x00ff00), 0);   /* 设容器背景色（注意 API） */
    lv_obj_remove_flag(page, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *label = lv_label_create(page);
    lv_label_set_text(label, "CONTENT");
    lv_obj_set_style_text_color(label, lv_color_hex(0x000000), 0);
    lv_obj_center(label);
}

static void sta_ui_home_body(lv_obj_t *page)
{
    /* 循环创建并配置所有页面 */
    for (int i = 0; i < HOME_PAGE_NUM; i++) {
        /* 1. 创建页面容器（父=主屏） */
        staUiStruct.homePage[i] = lv_obj_create(page);
        lv_obj_remove_style_all(staUiStruct.homePage[i]);

        /* 2. 统一配置尺寸与位置（图片区，避开顶部状态栏） */
        lv_obj_set_size(staUiStruct.homePage[i], UI_HOR_RES, UI_HOME_H);
        lv_obj_set_pos(staUiStruct.homePage[i], 0, UI_STRUCT_H);

        /* 3. 非首页默认隐藏（页面互斥显示） */
        if (i != 0) {
            lv_obj_add_flag(staUiStruct.homePage[i], LV_OBJ_FLAG_HIDDEN);
        }

        /* 4. 填充该页内容 */
        sta_ui_home_content(staUiStruct.homePage[i]);
    }
}

static void sta_ui_home_navbar(lv_obj_t *page)
{
    lv_obj_t *contant = lv_obj_create(page);
    lv_obj_remove_style_all(contant);
    lv_obj_set_size(contant, UI_HOR_RES, UI_HOME_NAVBAR_H);
    lv_obj_set_pos(contant, 0, UI_STRUCT_H + UI_HOME_H);   /* 导航栏 y=290，正好铺满底部 */
    lv_obj_set_style_bg_opa(contant, LV_OPA_COVER, 0);   /* 背景不透明（remove_style_all 后必须设，否则看不到颜色） */
    lv_obj_set_style_bg_color(contant, lv_color_hex(0x0000ff), 0);   /* 设容器背景色（注意 API） */

    lv_obj_set_flex_flow(contant, LV_FLEX_FLOW_ROW);                 /* 主轴=横向 */
    lv_obj_set_flex_align(contant,
                          LV_FLEX_ALIGN_CENTER,  /* 主轴两端对齐：第一个靠最左，最后一个靠最右 */
                          LV_FLEX_ALIGN_CENTER,         /* 交叉轴居中 */
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(contant, 8, 0);     /* 左右内边距 */

    lv_obj_t *label = lv_label_create(contant);
    lv_label_set_text(label, "HOME");
    lv_obj_set_style_text_color(label, lv_color_hex(0xFFFFFF), 0);
}

static void sta_ui_home(lv_obj_t *page)
{
    /* 首页整体根容器：把状态栏/页面/导航栏都收进去，方便整体隐藏/显示 */
    staUiStruct.homeContainer = lv_obj_create(page);
    lv_obj_remove_style_all(staUiStruct.homeContainer);
    lv_obj_set_size(staUiStruct.homeContainer, UI_HOR_RES, UI_VER_RES);
    lv_obj_set_pos(staUiStruct.homeContainer, 0, 0);

    sta_home_struct(staUiStruct.homeContainer);
    sta_ui_home_body(staUiStruct.homeContainer);
    sta_ui_home_navbar(staUiStruct.homeContainer);
}

/* 在 LVGL 适配器启动后调用；内部自动加锁 */
void Sta_Ui_Show(void)
{
    if (esp_lv_adapter_lock(-1) != ESP_OK) {
        return;
    }

    staUiStruct.basePage = lv_scr_act();
    lv_obj_set_style_bg_color(staUiStruct.basePage, lv_color_hex(0x101418), 0);
    sta_ui_home(staUiStruct.basePage);
    esp_lv_adapter_unlock();
}

void Sta_Ui_HardWare_Init(void)
{
    Drv_Lcd_Init();
    Drv_Touch_Init();                     /* 先把 CHSC5432 挂上 I2C 总线 */
    lv_display_t *disp = Drv_Lvgl_Init(); /* 返回真实 display 句柄 */

    esp_lcd_touch_handle_t tp = NULL;
    ESP_ERROR_CHECK(Drv_Touch_Create(&tp));

    esp_lv_adapter_touch_config_t touch_cfg = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, tp);
    lv_indev_t *touch = esp_lv_adapter_register_touch(&touch_cfg);
    assert(touch != NULL);

    App_Time_Update_Callback_Register(MINUTE|HOUR, sta_time_update_cb);

    Sta_Ui_Show();
}
