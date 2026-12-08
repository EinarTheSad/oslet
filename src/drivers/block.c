#include "block.h"

static block_device_t *devices[BLOCK_MAX_DEVICES];
static uint32_t device_count;

void block_init(void) {
    for (uint32_t i = 0; i < BLOCK_MAX_DEVICES; i++)
        devices[i] = 0;
    device_count = 0;
}

int block_register(block_device_t *device) {
    if (!device || !device->read || !device->sector_count ||
        device->sector_size < 512)
        return -1;

    for (uint32_t i = 0; i < device_count; i++) {
        if (devices[i] == device)
            return (int)i;
    }

    if (device_count >= BLOCK_MAX_DEVICES)
        return -1;

    devices[device_count] = device;
    return (int)device_count++;
}

int block_unregister(block_device_t *device) {
    if (!device)
        return -1;

    for (uint32_t i = 0; i < device_count; i++) {
        if (devices[i] != device)
            continue;
        for (uint32_t j = i + 1; j < device_count; j++)
            devices[j - 1] = devices[j];
        devices[--device_count] = 0;
        return 0;
    }
    return -1;
}

uint32_t block_device_count(void) {
    return device_count;
}

block_device_t *block_device_at(uint32_t index) {
    if (index >= device_count)
        return 0;
    return devices[index];
}

int block_read(block_device_t *device, uint64_t lba, uint32_t count,
               void *buffer) {
    if (!device || !device->read || !buffer || !count ||
        lba >= device->sector_count ||
        count > device->sector_count - lba)
        return -1;
    return device->read(device, lba, count, buffer);
}

int block_write(block_device_t *device, uint64_t lba, uint32_t count,
                const void *buffer) {
    if (!device || !device->write ||
        (device->flags & BLOCK_FLAG_READ_ONLY) || !buffer || !count ||
        lba >= device->sector_count ||
        count > device->sector_count - lba)
        return -1;
    return device->write(device, lba, count, buffer);
}
