#ifndef __DRV_SDCARD_H__
#define __DRV_SDCARD_H__

#include <stdint.h>
#include "esp_err.h"

#define MOUNT_POINT     "/0:"

esp_err_t Drv_Get_SdCard_Usage(uint64_t *out_total_bytes, uint64_t *out_free_bytes);
esp_err_t Drv_SD_Card_Init(void);

#endif