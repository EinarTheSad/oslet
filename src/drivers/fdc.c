#include "fdc.h"
#include "block.h"
#include "dma.h"
#include "../console.h"
#include "../irq/io.h"
#include "../task/task.h"
#include "../task/timer.h"

#define FDC_DOR   0x3F2
#define FDC_MSR   0x3F4
#define FDC_FIFO  0x3F5
#define FDC_CCR   0x3F7

#define FDC_CMD_SPECIFY 0x03
#define FDC_CMD_SENSE   0x08
#define FDC_CMD_SEEK    0x0F
#define FDC_CMD_READ    0x46
#define FDC_CMD_WRITE   0x45

#define DMA_READ  0x48
#define DMA_WRITE 0x44

typedef struct {
    uint8_t drive;
    uint8_t cylinders;
    uint8_t heads;
    uint8_t sectors_per_track;
    block_device_t device;
} floppy_t;

static floppy_t floppy[2];
static uint8_t fdc_buffer[512] __attribute__((aligned(4096)));
static volatile int fdc_lock;
static int fdc_ready;
static uint8_t fdc_motor_started[2];
static volatile uint32_t fdc_last_use;

static int fdc_wait(uint8_t set, uint8_t clear) {
    for (uint32_t i = 0; i < 1000000; i++) {
        uint8_t status = inb(FDC_MSR);
        if ((status & set) == set && (status & clear) == 0)
            return 0;
    }
    return -1;
}

static int fdc_send(uint8_t value) {
    if (fdc_wait(0x80, 0x40) != 0)
        return -1;
    outb(FDC_FIFO, value);
    return 0;
}

static int fdc_receive(uint8_t *value) {
    if (!value || fdc_wait(0xC0, 0) != 0)
        return -1;
    *value = inb(FDC_FIFO);
    return 0;
}

static int fdc_result(uint8_t result[7]) {
    for (int i = 0; i < 7; i++) {
        if (fdc_receive(&result[i]) != 0)
            return -1;
    }
    return 0;
}

static int fdc_seek(uint8_t drive, uint8_t head, uint8_t cylinder) {
    uint8_t st0, current_cylinder;
    if (fdc_send(FDC_CMD_SEEK) != 0 ||
        fdc_send((uint8_t)((head << 2) | drive)) != 0 ||
        fdc_send(cylinder) != 0)
        return -1;
    for (int i = 0; i < 100; i++) {
        timer_wait(1);
        if (fdc_send(FDC_CMD_SENSE) != 0 || fdc_receive(&st0) != 0)
            return -1;
        if (st0 == 0x80)
            continue;
        if (fdc_receive(&current_cylinder) != 0)
            return -1;
        return (st0 & 0x20) && current_cylinder == cylinder ? 0 : -1;
    }
    return -1;
}

static int fdc_recalibrate(uint8_t drive) {
    uint8_t st0, cylinder;
    for (int attempt = 0; attempt < 2; attempt++) {
        if (fdc_send(0x07) != 0 || fdc_send(drive) != 0)
            return -1;
        for (int i = 0; i < 200; i++) {
            timer_wait(1);
            if (fdc_send(FDC_CMD_SENSE) != 0 || fdc_receive(&st0) != 0)
                return -1;
            if (st0 == 0x80)
                continue;
            if (fdc_receive(&cylinder) != 0)
                return -1;
            if ((st0 & 0x20) && !(st0 & 0x10) && cylinder == 0)
                return 0;
            break;
        }
    }
    return -1;
}

static int fdc_transfer(floppy_t *disk, uint32_t lba, int write) {
    uint32_t sector = lba % disk->sectors_per_track + 1;
    uint32_t track = lba / disk->sectors_per_track;
    uint8_t head = track % disk->heads;
    uint8_t cylinder = track / disk->heads;
    uint32_t address = (uint32_t)(uintptr_t)fdc_buffer;
    uint8_t result[7];
    if (cylinder >= disk->cylinders || address >= 0x01000000 ||
        (address & 0xFFFF) > 0x10000 - sizeof(fdc_buffer))
        return -1;
    if (fdc_seek(disk->drive, head, cylinder) != 0)
        return -1;

    dma_setup_channel(2, address, sizeof(fdc_buffer),
                      write ? DMA_WRITE : DMA_READ);
    dma_start_channel(2);
    if (fdc_send(write ? FDC_CMD_WRITE : FDC_CMD_READ) != 0 ||
        fdc_send((uint8_t)((head << 2) | disk->drive)) != 0 ||
        fdc_send(cylinder) != 0 ||
        fdc_send(head) != 0 ||
        fdc_send((uint8_t)sector) != 0 ||
        fdc_send(2) != 0 ||
        fdc_send(disk->sectors_per_track) != 0 ||
        fdc_send(0x1B) != 0 ||
        fdc_send(0xFF) != 0) {
        dma_stop_channel(2);
        return -1;
    }

    int result_status = fdc_result(result);
    dma_stop_channel(2);
    if (result_status != 0 || (result[0] & 0xC0) ||
        result[1] || result[2])
        return -1;
    return 0;
}

static void fdc_select(floppy_t *disk) {
    outb(FDC_DOR, (uint8_t)(0x0C | (1u << (4 + disk->drive)) |
                            disk->drive));
    if (!fdc_motor_started[disk->drive]) {
        timer_wait(timer_get_frequency() / 2);
        fdc_motor_started[disk->drive] = 1;
        (void)fdc_recalibrate(disk->drive);
    }
    fdc_last_use = timer_get_ticks();
}

static void fdc_reset(void) {
    outb(FDC_DOR, 0);
    for (volatile uint32_t i = 0; i < 100000; i++);
    outb(FDC_DOR, 0x0C);
    outb(FDC_CCR, 0);
    for (int i = 0; i < 4; i++) {
        uint8_t st0, cylinder;
        if (fdc_send(FDC_CMD_SENSE) != 0 || fdc_receive(&st0) != 0)
            break;
        if (st0 != 0x80 && fdc_receive(&cylinder) != 0)
            break;
    }
    if (fdc_send(FDC_CMD_SPECIFY) == 0 &&
        fdc_send(0xDF) == 0)
        (void)fdc_send(0x02);
    fdc_motor_started[0] = fdc_motor_started[1] = 0;
}

static int fdc_transfer_retry(floppy_t *disk, uint32_t lba, int write) {
    for (int attempt = 0; attempt < 3; attempt++) {
        if (fdc_transfer(disk, lba, write) == 0)
            return 0;
        if (attempt == 2)
            break;
        fdc_reset();
        fdc_select(disk);
    }
    return -1;
}

static int floppy_read(block_device_t *device, uint64_t lba,
                       uint32_t count, void *buffer) {
    floppy_t *disk = device->context;
    uint8_t *out = buffer;
    if (!fdc_ready || !disk || !buffer)
        return -1;
    while (__sync_lock_test_and_set(&fdc_lock, 1))
        task_yield();
    for (uint32_t i = 0; i < count; i++) {
        fdc_select(disk);
        if (fdc_transfer_retry(disk, (uint32_t)lba + i, 0) != 0) {
            __sync_lock_release(&fdc_lock);
            return -1;
        }
        memcpy_s(out + i * 512, fdc_buffer, 512);
    }
    __sync_lock_release(&fdc_lock);
    return 0;
}

static int floppy_write(block_device_t *device, uint64_t lba,
                        uint32_t count, const void *buffer) {
    floppy_t *disk = device->context;
    const uint8_t *in = buffer;
    if (!fdc_ready || !disk || !buffer)
        return -1;
    while (__sync_lock_test_and_set(&fdc_lock, 1))
        task_yield();
    for (uint32_t i = 0; i < count; i++) {
        memcpy_s(fdc_buffer, in + i * 512, 512);
        fdc_select(disk);
        if (fdc_transfer_retry(disk, (uint32_t)lba + i, 1) != 0) {
            __sync_lock_release(&fdc_lock);
            return -1;
        }
    }
    __sync_lock_release(&fdc_lock);
    return 0;
}

static int floppy_refresh(block_device_t *device) {
    return fdc_media_changed(device);
}

static uint8_t fdc_cmos_type(uint8_t drive) {
    outb(0x70, 0x10);
    uint8_t types = inb(0x71);
    return drive == 0 ? (types >> 4) : (types & 0x0F);
}

void fdc_init(void) {
    static const uint8_t cylinders[] = {0, 40, 80, 80, 80, 80};
    static const uint8_t sectors[] = {0, 9, 15, 9, 18, 36};
    uint8_t types[2];
    fdc_ready = 0;

    for (uint8_t drive = 0; drive < 2; drive++) {
        types[drive] = fdc_cmos_type(drive);
        if (types[drive] == 0 || types[drive] >= sizeof(cylinders))
            continue;
        floppy_t *disk = &floppy[drive];
        disk->drive = drive;
        disk->cylinders = cylinders[types[drive]];
        disk->heads = 2;
        disk->sectors_per_track = sectors[types[drive]];
        disk->device.name[0] = 'F';
        disk->device.name[1] = 'D';
        disk->device.name[2] = '0' + drive;
        disk->device.name[3] = '\0';
        disk->device.sector_count = (uint64_t)disk->cylinders *
                                    disk->heads * disk->sectors_per_track;
        disk->device.sector_size = 512;
        disk->device.flags = BLOCK_FLAG_REMOVABLE | BLOCK_FLAG_FLOPPY;
        disk->device.context = disk;
        disk->device.read = floppy_read;
        disk->device.write = floppy_write;
        disk->device.refresh = floppy_refresh;
        fdc_ready = 1;
    }

    if (!fdc_ready)
        return;
    dma_init();
    fdc_reset();
    for (uint8_t drive = 0; drive < 2; drive++) {
        if (!types[drive] || types[drive] >= sizeof(cylinders))
            continue;
        if (block_register(&floppy[drive].device) < 0)
            fdc_ready = 0;
    }
}

int fdc_media_changed(block_device_t *device) {
    floppy_t *disk = device ? device->context : 0;
    if (!fdc_ready || !disk)
        return 0;
    while (__sync_lock_test_and_set(&fdc_lock, 1))
        task_yield();
    fdc_select(disk);
    int changed = (inb(FDC_CCR) & 0x80) != 0;
    if (changed) {
        // The change line only clears after the head steps
        (void)fdc_seek(disk->drive, 0, 1);
        (void)fdc_seek(disk->drive, 0, 0);
    }
    fdc_last_use = timer_get_ticks();
    __sync_lock_release(&fdc_lock);
    return changed;
}

void fdc_motor_tick(void) {
    if (!fdc_ready || fdc_lock ||
        (!fdc_motor_started[0] && !fdc_motor_started[1]))
        return;
    uint32_t freq = timer_get_frequency();
    if (timer_get_ticks() - fdc_last_use < (freq ? freq : 100) * 3)
        return;
    outb(FDC_DOR, 0x0C);
    fdc_motor_started[0] = fdc_motor_started[1] = 0;
}
