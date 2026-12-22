#include <limits.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "proj_cfg.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_codec_dev_vol.h"
#include "board.h"
#include "drv_xl9555.h"
#include "drv_es8311.h"

static const char *TAG = "Drv_ES8311";

static esp_codec_dev_handle_t s_codec_dev = NULL;           // codec 设备句柄
static const audio_codec_data_if_t *i2s_data_if = NULL;       // 数据接口句柄
static const audio_codec_ctrl_if_t *i2c_ctrl_if = NULL;       // 控制接口句柄
static const audio_codec_gpio_if_t *audio_gpio_if = NULL;       // GPIO 接口句柄
static const audio_codec_if_t *audio_codec_if = NULL;           // codec 接口句柄

static i2s_chan_handle_t i2s_tx_handle = NULL;
static i2c_master_bus_handle_t i2c_bus_handle = NULL;

static Es8311_Ctrl_Str es8311_ctrl = {
    .sample_rate = 0,
    .channel = 0,
    .volume = 50,
    .initialized = false,
    .muted = false,
    .codec_opened = false,
    .mode = ES8311_MODE_NONE,
};

/**
 * @brief  打开 ES8311 播放通路
 * @param  sample_rate      采样率，例如 48000
 * @param  channels         声道数，例如 2
 * @param  bits_per_sample  位宽，例如 16
 * @return ESP_OK 成功 / 其他失败
 */
static esp_err_t drv_es8311_open(uint32_t sample_rate, uint8_t channels, uint8_t bits_per_sample)
{
    if (s_codec_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_codec_dev_sample_info_t fs = {
        .sample_rate = sample_rate,
        .channel = channels,
        .bits_per_sample = bits_per_sample,
    };

    int ret = esp_codec_dev_open(s_codec_dev, &fs);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "codec open failed: %d", ret);
        /* 组件可能在返回错误前已把流标为打开。 */
        esp_codec_dev_close(s_codec_dev);
        return ESP_FAIL;
    }

    es8311_ctrl.codec_opened = true;
    es8311_ctrl.sample_rate = sample_rate;
    es8311_ctrl.channel = channels;

    if(Drv_ES8311_Mute(true) != ESP_OK) {
        ESP_LOGE(TAG, "set output mute failed");
        return ESP_FAIL;
    }

    if (Drv_Es8311_Set_Volume(es8311_ctrl.volume) != ESP_OK) {
        ESP_LOGE(TAG, "set output volume failed");
        return ESP_FAIL;
    }

    return ESP_OK;
}

/**
 * @brief  关闭 ES8311 播放通路
 */
static esp_err_t drv_es8311_close(void)
{
    if (s_codec_dev == NULL || !es8311_ctrl.codec_opened) {
        return ESP_OK;
    }

    Drv_ES8311_Mute(true);
    int ret = esp_codec_dev_close(s_codec_dev);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "codec close failed: %d", ret);
        return ESP_FAIL;
    }

    es8311_ctrl.codec_opened = false;
    return ESP_OK;
}

static esp_err_t drv_ES8311_DAC_start(uint32_t sample_rate, uint8_t channel)
{
    /* 第一次打开 DAC */
    if (s_codec_dev == NULL) 
    {
        /* 1. 配置 ES8311 接口 */
        es8311_codec_cfg_t es8311_cfg = {
            .ctrl_if = i2c_ctrl_if,
            .gpio_if = audio_gpio_if,
            .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
            .pa_pin = -1,
            .pa_reverted = false,
            .master_mode = false,
            .use_mclk = false,
            .hw_gain = {
                .pa_voltage = 5.0,
                .codec_dac_voltage = 3.3,
            }
        };

        audio_codec_if = es8311_codec_new(&es8311_cfg);
        if (audio_codec_if == NULL) {
            ESP_LOGE(TAG, "create ES8311 DAC interface failed");
            return ESP_FAIL;
        }

        /* 2. 使用 ES8311 接口句柄和数据接口创建顶层 codec 句柄 */
        esp_codec_dev_cfg_t dev_cfg = {
            .dev_type = ESP_CODEC_DEV_TYPE_OUT,
            .codec_if = audio_codec_if,
            .data_if = i2s_data_if,
        };
        s_codec_dev = esp_codec_dev_new(&dev_cfg);
        if (s_codec_dev == NULL) {
            audio_codec_delete_codec_if(audio_codec_if);
            audio_codec_if = NULL;
            return ESP_ERR_NO_MEM;
        }
        es8311_ctrl.mode = ES8311_MODE_DAC;
    }

    /* 同一设备：格式不变则保留已打开的流，格式变化才先关闭。 */
    if (es8311_ctrl.codec_opened) {
        if (es8311_ctrl.sample_rate == sample_rate && es8311_ctrl.channel == channel) {
            return ESP_OK;
        }
        esp_err_t ret = drv_es8311_close();
        if (ret != ESP_OK) {
            return ret;
        }
    }

    esp_err_t ret = drv_es8311_open(sample_rate, channel, 16);
    if (ret != ESP_OK) {
        return ret;
    }
    return ESP_OK;
}

void Drv_Es8311_Init(void)
{
    /* 1. 使用 I2S 总线句柄创建数据接口 */
    i2s_tx_handle = Board_I2S_Get_Tx_Handle();
    audio_codec_i2s_cfg_t i2s_cfg = {
        .tx_handle = i2s_tx_handle,
        .rx_handle = NULL,
    };
    i2s_data_if = audio_codec_new_i2s_data(&i2s_cfg);
    if (i2s_data_if == NULL) {
        ESP_LOGE(TAG, "create i2s data interface failed");
        return;
    }

    /* 2.使用 I2C 总线句柄创建控制接口 */
    i2c_bus_handle = Board_I2C_Get_Bus_Handle();
    audio_codec_i2c_cfg_t i2c_cfg = {
        .addr = ES8311_CODEC_DEFAULT_ADDR,
        .bus_handle = i2c_bus_handle,
        .clock_speed_hz = 400000,
    };
    i2c_ctrl_if = audio_codec_new_i2c_ctrl(&i2c_cfg);
    if (i2c_ctrl_if == NULL) {
        ESP_LOGE(TAG, "create i2c control interface failed");
        return;
    }

    /* 3. 创建 ES8311 接口句柄 */
    audio_gpio_if = audio_codec_new_gpio();
    if (audio_gpio_if == NULL) {
        ESP_LOGE(TAG, "create gpio interface failed");
        return;
    }

    /* 4. 配置扬声器使能 IO */
    Drv_XL9555_IO_Cfg(XL9555_SPK_EN, XL9555_DIR_OUT);

    /* 5. 更新 ES8311 控制结构状态 */
    es8311_ctrl.initialized = true;
    es8311_ctrl.mode = ES8311_MODE_NONE;
}

esp_err_t Drv_ES8311_StreamStop(ES8311_mode_t mode)
{
    if(mode == ES8311_MODE_DAC)
    {
        Drv_Es8311_PA_Enable(false);
    }
    return drv_es8311_close();
}

/**
 * @brief 启动音频流：上电 ES8311 时钟/参考 + 启用对应 I2S 通道
 * @param mode 工作模式 (DAC/ADC)
 * @return ESP_OK 成功，其他失败（已启用资源会被回滚）
 */
esp_err_t Drv_ES8311_StreamStart(ES8311_mode_t mode, uint32_t sample_rate, uint8_t channel)
{
    if(es8311_ctrl.initialized == false) {
        ESP_LOGE(TAG, "ES8311 not initialized");
        return ESP_ERR_INVALID_STATE;
    }

    switch (mode)
    {
    case ES8311_MODE_DAC:
        /* 启动播放通路 */
        return drv_ES8311_DAC_start(sample_rate, channel);
    case ES8311_MODE_ADC:
        return ESP_ERR_NOT_SUPPORTED; // 当前未配置 I2S RX

    default:
        ESP_LOGE(TAG, "invalid mode: %d", mode);
        return ESP_ERR_INVALID_ARG;
    }
}

esp_err_t Drv_ES8311_Mute(bool mute)
{
    if (s_codec_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t ret;
    ret = esp_codec_dev_set_out_mute(s_codec_dev, mute);
    if (ret == ESP_CODEC_DEV_OK) {
        es8311_ctrl.muted = mute;
        ESP_LOGI(TAG, "静音状态: %s", mute ? "开" : "关");
    }

    return ret;
}

uint8_t Drv_Es8311_Get_Volume(void)
{
    return es8311_ctrl.volume;
}

bool Drv_ES8311_Is_Muted(void)
{
    return es8311_ctrl.muted;
}

esp_err_t Drv_Es8311_Set_Volume(uint8_t volume)
{
    uint8_t set_vol;

    if (volume > 100) {
        volume = 100;
    }
    set_vol = volume;
    es8311_ctrl.volume = set_vol;


    if (s_codec_dev == NULL || !es8311_ctrl.codec_opened) {
        return ESP_ERR_INVALID_STATE;
    }

    int ret = esp_codec_dev_set_out_vol(s_codec_dev, volume);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "codec set volume failed: %d", ret);
        return ESP_FAIL;
    }

    return ESP_OK;
}

void Drv_Es8311_PA_Enable(bool enable)
{
    Drv_XL9555_Set_Val(XL9555_SPK_EN, enable ? 1 : 0);
}

/**
 * @brief 通过 codec 设备写入 PCM 数据
 * @param buf 数据缓冲区
 * @param len 要写入的字节数
 * @return ESP_OK 成功 / 其他失败
 */
esp_err_t Drv_ES8311_Write(uint8_t *buf, size_t len)
{
    if (buf == NULL || len == 0 || len > INT_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_codec_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int ret = esp_codec_dev_write(s_codec_dev, buf, (int)len);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "codec write failed: %d", ret);
        return ESP_FAIL;
    }
    return ESP_OK;
}

// /**
//  * @brief 从 I2S RX 通道读取 PCM 数据
//  * @param buf 数据缓冲区
//  * @param len 要读取的字节数
//  * @param bytes_read 实际读取字节数输出
//  * @param timeout_ms 超时（毫秒）
//  * @return ESP_OK 成功
//  */
// esp_err_t Drv_ES8311_Read(uint8_t *buf, size_t len, size_t *bytes_read, uint32_t timeout_ms)
// {
//     if (buf == NULL || len == 0 || bytes_read == NULL) {
//         return ESP_ERR_INVALID_ARG;
//     }
//     if (Audio_I2S_Rx_Chan == NULL) {
//         return ESP_ERR_INVALID_STATE;
//     }
//     return i2s_channel_read(Audio_I2S_Rx_Chan, buf, len, bytes_read,
//                             pdMS_TO_TICKS(timeout_ms));
// }
