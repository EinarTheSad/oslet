#pragma once
#include <stdint.h>
#include "block.h"

#define ATA_SECTOR_SIZE 512

extern uint32_t boot_device;

void ata_init(void);
void ata_use_usb(int enable);
void ata_use_ahci(int enable);
int ata_read_sectors(uint32_t lba, uint8_t sector_count, void *buffer);
int ata_write_sectors(uint32_t lba, uint8_t sector_count, const void *buffer);
int ata_identify(void);
block_device_t *ata_block_device(void);
