#pragma once
#include "block.h"

void fdc_init(void);
int fdc_media_changed(block_device_t *device);
void fdc_motor_tick(void);
