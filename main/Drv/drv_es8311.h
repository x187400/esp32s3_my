#ifndef __DRV_ES8311_H__
#define __DRV_ES8311_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/* ============================================================
 * ES8311 寄存器地址定义 (基于 Datasheet 完整寄存器映射)
 * ============================================================ */
/* ---- 0x00~0x08: 复位 & 时钟管理 (RESET & CLOCK MANAGER) ---- */
#define ES8311_RESET                 (0x00)  // 复位控制
#define ES8311_CLK_MGR1              (0x01)  // 时钟管理1 (MCLK/BCLK/ADC/DAC 时钟开关)
#define ES8311_CLK_MGR2              (0x02)  // 时钟管理2 (MCLK 预分频/倍频)
#define ES8311_ADC_OSR               (0x03)  // ADC 过采样率 (ADC OSR)
#define ES8311_DAC_OSR               (0x04)  // DAC 过采样率 (DAC OSR)
#define ES8311_CLK_DIV               (0x05)  // ADC/DAC MCLK 时钟分频
#define ES8311_BCLK_DIV              (0x06)  // BCLK 分频 & 反相
#define ES8311_LRCK_DIVH             (0x07)  // LRCK 分频高8位 + 三态控制
#define ES8311_LRCK_DIVL             (0x08)  // LRCK 分频低8位

/* ---- 0x09~0x0A: 串行数据端口 (SDP) ---- */
#define ES8311_SDP_IN                (0x09)  // 音频输入接口 (格式/字长/左右)
#define ES8311_SDP_OUT               (0x0A)  // 音频输出接口 (格式/字长/左右)

/* ---- 0x0B~0x14: 系统控制 (SYSTEM) ---- */
#define ES8311_PWRUP_SEQ1            (0x0B)  // 上电时序 A/B
#define ES8311_PWRUP_SEQ2            (0x0C)  // 上电时序 B/C
#define ES8311_ANA_POWER             (0x0D)  // 模拟电路电源控制
#define ES8311_PGA_MODULATOR         (0x0E)  // PGA / Modulator 控制
#define ES8311_LOWPOWER_MODE         (0x0F)  // 低功耗模式
#define ES8311_VMID_BIAS             (0x10)  // VMID / 偏置控制
#define ES8311_SYSTEM_INTERNAL       (0x11)  // 内部使用 (VSEL)
#define ES8311_DAC_POWER             (0x12)  // DAC 电源控制
#define ES8311_HP_DRIVER             (0x13)  // 耳机驱动控制
#define ES8311_DMIC_PGA_GAIN         (0x14)  // DMIC / PGA 增益选择

/* ---- 0x15~0x1C: ADC 控制 (ADC) ---- */
#define ES8311_ADC_RAMP_DMIC         (0x15)  // ADC 软 ramp / DMIC 配置
#define ES8311_ADC_SYNC_GAIN         (0x16)  // ADC 同步 / 极性 / 数字增益
#define ES8311_ADC_VOLUME            (0x17)  // ADC 音量 (-95.5dB ~ +32dB, 0.5dB/step)
#define ES8311_ALC_CONTROL           (0x18)  // ALC 使能 / 自动静音 / 窗口
#define ES8311_ALC_LEVEL             (0x19)  // ALC 目标最大/最小电平
#define ES8311_ADC_AUTOMUTE          (0x1A)  // ADC 自动静音窗口 & 噪声门限
#define ES8311_ADC_AUTOMUTE_VOL_HPF1 (0x1B)  // ADC 自动静音输出增益 / HPF 第1级
#define ES8311_ADC_EQ_HPF2           (0x1C)  // ADC EQ 旁路 / HPF 第2级

/* ---- 0x1D~0x30: ADC EQ 系数 (ADCEQ) ---- */
#define ES8311_ADCEQ_B0_HI           (0x1D)  // B0[29:24]
#define ES8311_ADCEQ_B0_MH           (0x1E)  // B0[23:16]
#define ES8311_ADCEQ_B0_ML           (0x1F)  // B0[15:8]
#define ES8311_ADCEQ_B0_LO           (0x20)  // B0[7:0]
#define ES8311_ADCEQ_A1_HI           (0x21)  // A1[29:24]
#define ES8311_ADCEQ_A1_MH           (0x22)  // A1[23:16]
#define ES8311_ADCEQ_A1_ML           (0x23)  // A1[15:8]
#define ES8311_ADCEQ_A1_LO           (0x24)  // A1[7:0]
#define ES8311_ADCEQ_A2_HI           (0x25)  // A2[29:24]
#define ES8311_ADCEQ_A2_MH           (0x26)  // A2[23:16]
#define ES8311_ADCEQ_A2_ML           (0x27)  // A2[15:8]
#define ES8311_ADCEQ_A2_LO           (0x28)  // A2[7:0]
#define ES8311_ADCEQ_B1_HI           (0x29)  // B1[29:24]
#define ES8311_ADCEQ_B1_MH           (0x2A)  // B1[23:16]
#define ES8311_ADCEQ_B1_ML           (0x2B)  // B1[15:8]
#define ES8311_ADCEQ_B1_LO           (0x2C)  // B1[7:0]
#define ES8311_ADCEQ_B2_HI           (0x2D)  // B2[29:24]
#define ES8311_ADCEQ_B2_MH           (0x2E)  // B2[23:16]
#define ES8311_ADCEQ_B2_ML           (0x2F)  // B2[15:8]
#define ES8311_ADCEQ_B2_LO           (0x30)  // B2[7:0]

/* ---- 0x31~0x37: DAC 控制 (DAC) ---- */
#define ES8311_DAC_MUTE_INV          (0x31)  // DAC 静音 / 反相 / 抖动控制
#define ES8311_DAC_VOLUME            (0x32)  // DAC 音量 (-95.5dB ~ +32dB, 0.5dB/step)
#define ES8311_DAC_OFFSET            (0x33)  // DAC 偏移量
#define ES8311_DRC_CONTROL           (0x34)  // DRC 使能 / 窗口大小
#define ES8311_DRC_LEVEL             (0x35)  // DRC 目标最大/最小电平
#define ES8311_DAC_RESERVED          (0x36)  // (预留, 数据手册未列出位定义)
#define ES8311_DAC_RAMP_EQBYP        (0x37)  // DAC 软 ramp / EQ 旁路

/* ---- 0x38~0x43: DAC EQ 系数 (DACEQ) ---- */
#define ES8311_DACEQ_B0_HI           (0x38)  // B0[29:24]
#define ES8311_DACEQ_B0_MH           (0x39)  // B0[23:16]
#define ES8311_DACEQ_B0_ML           (0x3A)  // B0[15:8]
#define ES8311_DACEQ_B0_LO           (0x3B)  // B0[7:0]
#define ES8311_DACEQ_B1_HI           (0x3C)  // B1[29:24]
#define ES8311_DACEQ_B1_MH           (0x3D)  // B1[23:16]
#define ES8311_DACEQ_B1_ML           (0x3E)  // B1[15:8]
#define ES8311_DACEQ_B1_LO           (0x3F)  // B1[7:0]
#define ES8311_DACEQ_A1_HI           (0x40)  // A1[29:24]
#define ES8311_DACEQ_A1_MH           (0x41)  // A1[23:16]
#define ES8311_DACEQ_A1_ML           (0x42)  // A1[15:8]
#define ES8311_DACEQ_A1_LO           (0x43)  // A1[7:0]

/* ---- 0x44~0x45: GPIO & 通用 (GPIO / GP) ---- */
#define ES8311_GPIO_DATA_ROUTE       (0x44)  // GPIO / ADC↔DAC 数据路由
#define ES8311_GP_INTERNAL           (0x45)  // 通用 / 内部控制 + BCLK/LRCK 上拉

/* ---- 0xFA: I2C 初始化 ---- */
#define ES8311_I2C_INIT              (0xFA)  // I2C 初始化 (INI_REG 复位寄存器到默认值)

/* ---- 0xFC~0xFF: 状态 & 芯片 ID (只读) ---- */
#define ES8311_FLAG_STATUS           (0xFC)  // 状态标志 (CSM 状态 / 自动静音标志, 只读)
#define ES8311_CHIP_ID1              (0xFD)  // 芯片 ID1: 固定 0x83 (只读)
#define ES8311_CHIP_ID2              (0xFE)  // 芯片 ID2: 固定 0x11 (只读)
#define ES8311_CHIP_VERSION          (0xFF)  // 芯片版本: 0x00 (只读)

/* 工作模式 */
typedef enum {
    ES8311_MODE_NONE = 0x00,   // 未选择模式
    ES8311_MODE_DAC = 0x01,    // 仅播放
    ES8311_MODE_ADC = 0x02,    // 仅录音
} ES8311_mode_t;

typedef struct {
    uint8_t volume;      // 当前音量 0-100
    bool    initialized; // 是否已初始化
    bool    muted;       // 是否静音
    bool    codec_opened; // codec 是否已打开
    ES8311_mode_t mode;   // 当前工作模式 (DAC/ADC/None)
    uint32_t sample_rate; // 当前采样率
    uint8_t  channel;      // 当前声道数
} Es8311_Ctrl_Str;

/**
 * @brief  初始化 ES8311 驱动，负责创造句柄
 */
void Drv_Es8311_Init(void);

/* 16 位 DAC 播放流：44.1/48 kHz，单/双声道。调用方需串行操作。 */
esp_err_t Drv_ES8311_StreamStart(ES8311_mode_t mode, uint32_t sample_rate, uint8_t channel);
/* 关闭流但保留设备对象；不控制板载功放。 */
esp_err_t Drv_ES8311_StreamStop(ES8311_mode_t mode);

/**
 * @brief  设置播放静音状态
 * @param  mute true 静音 / false 取消静音
 */
esp_err_t Drv_ES8311_Mute(bool mute);

/**
 * @brief  获取当前保存的音量
 * @return 0~100
 */
uint8_t Drv_Es8311_Get_Volume(void);
bool Drv_ES8311_Is_Muted(void);

/**
 * @brief  设置播放音量
 * @param  volume 0~100，100 约等于 0dB
 */
esp_err_t Drv_Es8311_Set_Volume(uint8_t volume);

/**
 * @brief  控制板载扬声器功放使能（XL9555 SPK_EN）
 * @param  enable true 打开 / false 关闭
 */
void Drv_Es8311_PA_Enable(bool enable);

/**
 * @brief  通过 codec 设备写入 PCM 数据（阻塞直至写入完成或组件超时）
 * @param  buf  数据缓冲区
 * @param  len  要写入的字节数
 * @return ESP_OK 成功 / 其他失败
 */
esp_err_t Drv_ES8311_Write(uint8_t *buf, size_t len);

#endif