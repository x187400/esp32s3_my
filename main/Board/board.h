#ifndef __BOARD_H__
#define __BOARD_H__

#include "driver/i2c_master.h"
#include "driver/spi_common.h"
#include "driver/i2s_common.h"

typedef void (*i2c_int_handler_t)(void *arg);

void Board_I2C_Init(void);
i2c_master_bus_handle_t Board_I2C_Get_Bus_Handle(void);


void Borad_SPI_Init(void);
void Board_I2S_Init(void);
i2s_chan_handle_t Board_I2S_Get_Tx_Handle(void);
void I2C_Interupt_Callback_Register(i2c_int_handler_t cb);

#endif