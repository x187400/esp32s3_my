#ifndef __STA_UI_HOME_H__
#define __STA_UI_HOME_H__

#include "lvgl.h"

#define UI_HOR_RES      240
#define UI_VER_RES      320
#define HOME_PAGE_NUM   1

#define UI_STRUCT_H         30
#define UI_HOME_NAVBAR_H    30
#define UI_HOME_H           UI_VER_RES - UI_STRUCT_H - UI_HOME_NAVBAR_H

typedef struct
{
    lv_obj_t * homeContainer;                     /* 首页整体根容器（状态栏+页面+导航栏） */
    lv_obj_t * homePage[HOME_PAGE_NUM];
    lv_obj_t * basePage;
}Sta_Ui_t;


/* 竖屏基础 UI：静态色块与文字 */
void Sta_Ui_Show(void);
void Sta_Ui_HardWare_Init(void);

#endif