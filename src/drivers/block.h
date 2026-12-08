#pragma once
#include <stdint.h>

#define BLOCK_MAX_DEVICES 128
#define BLOCK_NAME_MAX 16

#define BLOCK_FLAG_REMOVABLE 0x01
#define BLOCK_FLAG_READ_ONLY 0x02
#define BLOCK_FLAG_OPTICAL   0x04
#define BLOCK_FLAG_FLOPPY    0x08

typedef struct block_device block_device_t;

typedef int (*block_read_fn)(block_device_t *device, uint64_t lba,
                             uint32_t count, void *buffer);
typedef int (*block_refresh_fn)(block_device_t *device);
typedef int (*block_write_fn)(block_device_t *device, uint64_t lba,
                              uint32_t count, const void *buffer);

struct block_device {
    char name[BLOCK_NAME_MAX];
    uint64_t sector_count;
    uint32_t sector_size;
    uint32_t flags;
    void *context;
    block_read_fn read;
    block_write_fn write;
    // Re-reads the medium state; returns 1 if the medium changed
    block_refresh_fn refresh;
};

void block_init(void);
int block_register(block_device_t *device);
int block_unregister(block_device_t *device);
uint32_t block_device_count(void);
block_device_t *block_device_at(uint32_t index);
int block_read(block_device_t *device, uint64_t lba, uint32_t count,
               void *buffer);
int block_write(block_device_t *device, uint64_t lba, uint32_t count,
                const void *buffer);
