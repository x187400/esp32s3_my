#ifndef __STA_UI_HOME_H__
#define __STA_UI_HOME_H__

#include "lvgl.h"

#define UI_HOR_RES      240
#define UI_VER_RES      320
#define HOME_PAGE_NUM   3

#define UI_STRUCT_H         30
#define UI_HOME_NAVBAR_H    30
#define UI_HOME_H           UI_VER_RES - UI_STRUCT_H - UI_HOME_NAVBAR_H

/* 首页图标点击后进入的应用页面 ID */
typedef enum {
    HOME_APP_NONE = 0,
    HOME_APP_MUSIC,
    HOME_APP_MAX,
} Sta_Ui_Home_App_e;

typedef struct
{
    lv_obj_t * homeContainer;                     /* 首页整体根容器（状态栏+页面+导航栏） */
    lv_obj_t * homePage[HOME_PAGE_NUM];
    lv_obj_t * appPage[HOME_APP_MAX];             /* 应用页面容器，首次进入时创建 */
    lv_obj_t * basePage;
}Sta_Ui_t;

/* 首页页面描述：新增应用时只需在 s_home_page_cfg 中追加一项，
 * 创建循环无需改动。 */
typedef struct {
    const char *img_path;                /* 页面主图（SPIFFS 路径），无图可为 NULL */
    const char *text;                    /* 页面显示名称（英文），可为 NULL */
    Sta_Ui_Home_App_e app;               /* 点击图标后进入的应用页面，HOME_APP_NONE 表示不可点击 */
} Sta_Ui_Home_Page_Cfg_t;

/* 竖屏基础 UI：静态色块与文字 */
void Sta_Ui_Show(void);
void Sta_Ui_HardWare_Init(void);

#endif