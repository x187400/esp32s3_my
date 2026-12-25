#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "drv_lcd.h"
#include "drv_touch.h"
#include "drv_spiffs.h"
#include "esp_lv_adapter.h"
#include "app_wifi.h"
#include "app_es8311.h"
#include "sta_ui_home.h"

/* 竖屏 (240x320) 静态基础 UI：仅显示色块与文字。 */

static const char *TAG = "Sta_Ui_Home";

static lv_obj_t *s_time_label = NULL;
static lv_obj_t *s_nav_dot[HOME_PAGE_NUM] = {NULL};   /* 页面指示圆点，供切换页面时高亮 */

static Sta_Ui_t staUiStruct = {
    .homePage = {NULL},
    .appPage = {NULL},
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

static void sta_ui_home_placeholder(lv_obj_t *page)
{
    lv_obj_t *label = lv_label_create(page);
    lv_label_set_text(label, "CONTENT");
    lv_obj_set_style_text_color(label, lv_color_hex(0xFFFFFF), 0);
}

static const Sta_Ui_Home_Page_Cfg_t s_home_page_cfg[HOME_PAGE_NUM] = {
    [0] = { .img_path = IMG_PATH_MUSIC_DISC, .text = "Music", .app = HOME_APP_MUSIC },
    [1] = { .img_path = NULL, .text = NULL, .app = HOME_APP_NONE },
    [2] = { .img_path = NULL, .text = NULL, .app = HOME_APP_NONE },
};

/* 图片描述符必须与页面同生命周期，且不能被移动 */
static lv_image_dsc_t s_page_img[HOME_PAGE_NUM];

/* 音乐页面图标及状态 */
static lv_image_dsc_t s_music_back_dsc;
static lv_image_dsc_t s_music_list_dsc;
static lv_image_dsc_t s_music_cover_dsc;
static lv_image_dsc_t s_music_prev_dsc;
static lv_image_dsc_t s_music_next_dsc;
static lv_image_dsc_t s_music_play_dsc;
static lv_image_dsc_t s_music_stop_dsc;
static lv_obj_t *s_music_play_img = NULL;
static lv_obj_t *s_music_song_label = NULL;
static lv_timer_t *s_music_state_timer = NULL;

/* 应用页面返回首页 */
static void sta_ui_home_back_click_cb(lv_event_t *e)
{
    lv_obj_t *app_page = (lv_obj_t *)lv_event_get_user_data(e);
    if (app_page != NULL) {
        lv_obj_add_flag(app_page, LV_OBJ_FLAG_HIDDEN);
    }
    if (staUiStruct.homeContainer != NULL) {
        lv_obj_remove_flag(staUiStruct.homeContainer, LV_OBJ_FLAG_HIDDEN);
    }
}

static void sta_ui_music_list_click_cb(lv_event_t *e)
{
    (void)e;
    ESP_LOGI(TAG, "music list clicked");
}

static void sta_ui_music_prev_click_cb(lv_event_t *e)
{
    (void)e;
    ESP_LOGI(TAG, "music previous clicked");
}

static void sta_ui_music_next_click_cb(lv_event_t *e)
{
    (void)e;
    ESP_LOGI(TAG, "music next clicked");
}

/* 创建音乐页图标：SPIFFS 加载、缩放至指定尺寸、统一浅色着色 */
static lv_obj_t *sta_ui_music_add_icon(lv_obj_t *parent, lv_image_dsc_t *dsc,
                                       const char *path, int32_t x, int32_t y,
                                       int32_t w, int32_t h,
                                       lv_event_cb_t cb, void *user_data)
{
    if (dsc == NULL || path == NULL) {
        return NULL;
    }
    if (!Drv_Spiffs_Load_Image(path, dsc)) {
        ESP_LOGW(TAG, "load image failed: %s", path);
        return NULL;
    }
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, dsc);
    lv_obj_set_size(img, w, h);
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
    lv_obj_set_pos(img, x, y);
    lv_obj_set_style_image_recolor(img, lv_color_hex(0xE6EDF3), 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    if (cb != NULL) {
        lv_obj_add_flag(img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(img, cb, LV_EVENT_CLICKED, user_data);
    }
    return img;
}

/* 根据播放状态更新播放/停止图标和歌曲名 */
static void sta_ui_music_update_state(void)
{
    if (s_music_play_img == NULL) {
        return;
    }

    App_Es8311_Status_t status;
    App_Es8311_Get_Status(&status);

    const lv_image_dsc_t *src = &s_music_play_dsc;
    if (status.state == AUDIO_STATE_PLAYING && s_music_stop_dsc.data != NULL) {
        src = &s_music_stop_dsc;
    }
    if (lv_image_get_src(s_music_play_img) != (const void *)src) {
        lv_image_set_src(s_music_play_img, src);
        lv_image_set_inner_align(s_music_play_img, LV_IMAGE_ALIGN_STRETCH);
    }

    if (s_music_song_label != NULL) {
        const char *song = (status.song[0] != '\0') ? status.song : "Music";
        if (strcmp(lv_label_get_text(s_music_song_label), song) != 0) {
            lv_label_set_text(s_music_song_label, song);
        }
    }
}

static void sta_ui_music_play_click_cb(lv_event_t *e)
{
    (void)e;

    App_Es8311_Status_t status;
    App_Es8311_Get_Status(&status);

    if (status.state == AUDIO_STATE_PLAYING) {
        App_Es8311_Play_Action(AUDIO_CMD_STOP);
    } else {
        App_Es8311_PlayerOpen();
        App_Es8311_Play_Action(AUDIO_CMD_PLAY);
    }
    sta_ui_music_update_state();
}

static void sta_ui_music_state_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if (staUiStruct.appPage[HOME_APP_MUSIC] == NULL ||
        lv_obj_is_hidden(staUiStruct.appPage[HOME_APP_MUSIC])) {
        return;
    }
    sta_ui_music_update_state();
}

static void sta_ui_music_app_page_build(lv_obj_t *page)
{
    /* 顶部栏：返回 / 标题 / 列表入口 */
    sta_ui_music_add_icon(page, &s_music_back_dsc, IMG_PATH_BACKUP,
                          10, 6, 36, 36, sta_ui_home_back_click_cb, page);

    lv_obj_t *title = lv_label_create(page);
    lv_label_set_text(title, "Music");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xE6EDF3), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 14);

    sta_ui_music_add_icon(page, &s_music_list_dsc, IMG_PATH_MUSICLIST,
                          194, 6, 36, 36, sta_ui_music_list_click_cb, NULL);

    /* 中间封面 */
    sta_ui_music_add_icon(page, &s_music_cover_dsc, IMG_PATH_MUSIC_DISC,
                          56, 56, 128, 128, NULL, NULL);

    /* 歌曲名称 */
    lv_obj_t *song = lv_label_create(page);
    lv_obj_set_width(song, 220);
    lv_obj_set_style_text_align(song, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(song, &lv_font_source_han_sans_sc_16_cjk, 0);
    lv_obj_set_style_text_color(song, lv_color_hex(0xE6EDF3), 0);
    lv_label_set_long_mode(song, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(song, "Music");
    lv_obj_align(song, LV_ALIGN_TOP_MID, 0, 194);
    s_music_song_label = song;

    /* 控制栏：上一首 / 播放停止切换 / 下一首 */
    sta_ui_music_add_icon(page, &s_music_prev_dsc, IMG_PATH_PREVIOUS_TRACK,
                          22, 240, 44, 44, sta_ui_music_prev_click_cb, NULL);

    s_music_play_img = sta_ui_music_add_icon(page, &s_music_play_dsc, IMG_PATH_PLAY_BLOCK,
                                             92, 234, 56, 56, sta_ui_music_play_click_cb, NULL);
    if (s_music_play_img != NULL &&
        !Drv_Spiffs_Load_Image(IMG_PATH_STOP, &s_music_stop_dsc)) {
        ESP_LOGW(TAG, "load image failed: %s", IMG_PATH_STOP);
    }

    sta_ui_music_add_icon(page, &s_music_next_dsc, IMG_PATH_NEXT_TRACK,
                          174, 240, 44, 44, sta_ui_music_next_click_cb, NULL);

    sta_ui_music_update_state();
    if (s_music_state_timer == NULL) {
        s_music_state_timer = lv_timer_create(sta_ui_music_state_timer_cb, 300, NULL);
    }
}

/* 按应用类型构建对应页面 */
static void sta_ui_app_page_build(Sta_Ui_Home_App_e app, lv_obj_t *page)
{
    switch (app) {
    case HOME_APP_MUSIC:
        sta_ui_music_app_page_build(page);
        break;
    default:
        break;
    }
}

/* 打开应用页面：首次进入时创建，之后复用；同时隐藏首页 */
static void sta_ui_home_open_app(Sta_Ui_Home_App_e app)
{
    if (app <= HOME_APP_NONE || app >= HOME_APP_MAX) {
        return;
    }
    if (staUiStruct.appPage[app] == NULL) {
        lv_obj_t *app_page = lv_obj_create(staUiStruct.basePage);
        lv_obj_remove_style_all(app_page);
        lv_obj_set_size(app_page, UI_HOR_RES, UI_VER_RES);
        lv_obj_set_pos(app_page, 0, 0);
        lv_obj_set_style_bg_opa(app_page, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(app_page, lv_color_hex(0x101418), 0);
        sta_ui_app_page_build(app, app_page);
        staUiStruct.appPage[app] = app_page;
    }
    for (int i = 0; i < HOME_APP_MAX; i++) {
        if (staUiStruct.appPage[i] != NULL) {
            lv_obj_add_flag(staUiStruct.appPage[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    lv_obj_add_flag(staUiStruct.homeContainer, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(staUiStruct.appPage[app], LV_OBJ_FLAG_HIDDEN);
    if (app == HOME_APP_MUSIC) {
        sta_ui_music_update_state();
    }
}

static void sta_ui_home_icon_click_cb(lv_event_t *e)
{
    Sta_Ui_Home_App_e app = (Sta_Ui_Home_App_e)(uintptr_t)lv_event_get_user_data(e);
    sta_ui_home_open_app(app);
}

/* 加载并显示页面主图（PNG 原始数据常驻，解码由 LVGL 图片解码器完成） */
static void sta_ui_home_add_image(lv_obj_t *page, uint32_t index, const char *path, Sta_Ui_Home_App_e app)
{
    if (path == NULL) {
        return;
    }
    if (!Drv_Spiffs_Load_Image(path, &s_page_img[index])) {
        ESP_LOGW(TAG, "load image failed: %s", path);
        return;
    }
    lv_obj_t *img = lv_image_create(page);
    lv_image_set_src(img, &s_page_img[index]);
    if (app != HOME_APP_NONE) {
        lv_obj_add_flag(img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(img, sta_ui_home_icon_click_cb, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)app);
    }
}

/* 在页面主图下方显示名称（页面使用纵向 flex 布局，自动排在图片后面） */
static void sta_ui_home_add_text(lv_obj_t *page, const char *text)
{
    if (text == NULL) {
        return;
    }
    lv_obj_t *label = lv_label_create(page);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0xE6EDF3), 0);
}

static void sta_ui_home_body(lv_obj_t *page)
{
    /* 循环创建并配置所有页面 */
    for (int i = 0; i < HOME_PAGE_NUM; i++) {
        /* 1. 创建页面容器（父=主屏）；本身透明，背景统一由 homeContainer 提供 */
        staUiStruct.homePage[i] = lv_obj_create(page);
        lv_obj_remove_style_all(staUiStruct.homePage[i]);
        lv_obj_remove_flag(staUiStruct.homePage[i], LV_OBJ_FLAG_CLICKABLE);

        /* 2. 统一配置尺寸与位置（图片区，避开顶部状态栏） */
        lv_obj_set_size(staUiStruct.homePage[i], UI_HOR_RES, UI_HOME_H);
        lv_obj_set_pos(staUiStruct.homePage[i], 0, UI_STRUCT_H);

        /* 页面内容纵向居中布局：主图在上，名称在下 */
        lv_obj_set_flex_flow(staUiStruct.homePage[i], LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(staUiStruct.homePage[i],
                              LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(staUiStruct.homePage[i], 8, 0);

        /* 3. 非首页默认隐藏（页面互斥显示） */
        if (i != 0) {
            lv_obj_add_flag(staUiStruct.homePage[i], LV_OBJ_FLAG_HIDDEN);
        }

        /* 4. 按页面配置填充内容：主图 / 名称 / 占位文字 */
        const Sta_Ui_Home_Page_Cfg_t *cfg = &s_home_page_cfg[i];
        sta_ui_home_add_image(staUiStruct.homePage[i], (uint32_t)i, cfg->img_path, cfg->app);
        sta_ui_home_add_text(staUiStruct.homePage[i], cfg->text);
        if (cfg->img_path == NULL && cfg->text == NULL) {
            sta_ui_home_placeholder(staUiStruct.homePage[i]);
        }
    }
}

static void sta_ui_home_navbar(lv_obj_t *page)
{
    lv_obj_t *contant = lv_obj_create(page);
    lv_obj_remove_style_all(contant);
    lv_obj_set_size(contant, UI_HOR_RES, UI_HOME_NAVBAR_H);
    lv_obj_set_pos(contant, 0, UI_STRUCT_H + UI_HOME_H);   /* 导航栏 y=290，正好铺满底部 */

    lv_obj_set_flex_flow(contant, LV_FLEX_FLOW_ROW);                 /* 主轴=横向 */
    lv_obj_set_flex_align(contant,
                          LV_FLEX_ALIGN_CENTER,  /* 主轴两端对齐：第一个靠最左，最后一个靠最右 */
                          LV_FLEX_ALIGN_CENTER,         /* 交叉轴居中 */
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(contant, 8, 0);     /* 左右内边距 */

    /* 页面指示栏：圆点数量跟随内容页数量，当前页高亮第一个 */
    lv_obj_set_style_pad_column(contant, 12, 0); /* 圆点间距 */
    for (int i = 0; i < HOME_PAGE_NUM; i++) {
        lv_obj_t *dot = lv_obj_create(contant);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, 8, 8);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(dot,
                                  (i == 0) ? lv_color_hex(0xFFFFFF)
                                           : lv_color_hex(0x666666), 0);
        s_nav_dot[i] = dot;                      /* 保存指针，供切页时高亮 */
    }
}

static void sta_ui_home(lv_obj_t *page)
{
    /* 首页整体根容器：把状态栏/页面/导航栏都收进去，方便整体隐藏/显示 */
    staUiStruct.homeContainer = lv_obj_create(page);
    lv_obj_remove_style_all(staUiStruct.homeContainer);
    lv_obj_set_size(staUiStruct.homeContainer, UI_HOR_RES, UI_VER_RES);
    lv_obj_set_pos(staUiStruct.homeContainer, 0, 0);

    /* 首页统一背景：只设一次在根容器上，子页面保持透明透出该背景 */
    lv_obj_set_style_bg_opa(staUiStruct.homeContainer, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(staUiStruct.homeContainer, lv_color_hex(0x101418), 0);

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
