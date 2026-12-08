#pragma once
#include <stdint.h>
#include "block.h"

void ahci_init(void);
int ahci_ready(void);
const char *ahci_status(void);
block_device_t *ahci_block_device(void);
int ahci_read_sectors(uint32_t lba, uint8_t sector_count, void *buffer);
int ahci_write_sectors(uint32_t lba, uint8_t sector_count, const void *buffer);
