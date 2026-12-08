#include "ata.h"
#include "ahci.h"
#include "usb.h"
#include "block.h"
#include "../irq/io.h"
#include "../task/task.h"
#include "../task/timer.h"

static uint16_t ata_io_base = 0x1F0;
static uint16_t ata_control_base = 0x3F6;
static uint8_t ata_drive_select;

#define ATA_PRIMARY_IO      ata_io_base
#define ATA_PRIMARY_CONTROL ata_control_base

#define ATA_REG_DATA       0
#define ATA_REG_ERROR      1
#define ATA_REG_SECCOUNT   2
#define ATA_REG_LBA_LO     3
#define ATA_REG_LBA_MID    4
#define ATA_REG_LBA_HI     5
#define ATA_REG_DRIVE      6
#define ATA_REG_STATUS     7
#define ATA_REG_COMMAND    7

#define ATA_CMD_READ_PIO   0x20
#define ATA_CMD_WRITE_PIO  0x30
#define ATA_CMD_IDENTIFY   0xEC
#define ATA_CMD_IDENTIFY_PACKET 0xA1
#define ATA_CMD_PACKET     0xA0

#define ATA_SR_BSY   0x80
#define ATA_SR_DRDY  0x40
#define ATA_SR_DRQ   0x08
#define ATA_SR_ERR   0x01
#define ATA_POLL_LIMIT 1000000u

static inline void ata_400ns_delay(void);

/* Runtime flag: whether the controller supports cache-flush (0xE7).
 * Some emulators (PCem) and older controllers report ERR for flush even
 * though data was written. We detect that and disable flush at runtime
 * to avoid constant ERR loops. */
static int ata_flush_supported = 1;
static int ata_usb_mode = 0;
static int ata_ahci_mode = 0;

static volatile int ata_driver_lock = 0;
typedef struct {
    uint16_t io_base;
    uint16_t control_base;
    uint8_t drive;
    uint8_t atapi;
} ata_block_context_t;

static block_device_t ata_blocks[4];
static ata_block_context_t ata_contexts[4] = {
    {0x1F0, 0x3F6, 0, 0}, {0x1F0, 0x3F6, 1, 0},
    {0x170, 0x376, 0, 0}, {0x170, 0x376, 1, 0}
};
static uint8_t ata_registered[4];
static volatile int ata_context_lock;

static int ata_atapi_read(uint64_t lba, uint32_t count,
                          uint32_t sector_size, void *buffer);
static int ata_atapi_packet(const uint8_t cdb[12], void *buffer,
                            uint32_t length);
static void ata_acquire(void);
static void ata_release(void);

static void ata_context_acquire(void) {
    while (__sync_lock_test_and_set(&ata_context_lock, 1))
        task_yield();
}

static void ata_context_release(void) {
    __sync_lock_release(&ata_context_lock);
}

static int ata_block_read(block_device_t *device, uint64_t lba,
                          uint32_t count, void *buffer) {
    ata_block_context_t *context = device->context;
    if (context->atapi) {
        if (lba > UINT32_MAX || count > UINT32_MAX / device->sector_size ||
            lba + count > device->sector_count)
            return -1;
        ata_context_acquire();
        uint16_t old_io = ata_io_base;
        uint16_t old_control = ata_control_base;
        uint8_t old_drive = ata_drive_select;
        ata_io_base = context->io_base;
        ata_control_base = context->control_base;
        ata_drive_select = context->drive;
        ata_acquire();
        int result = ata_atapi_read(lba, count, device->sector_size, buffer);
        ata_release();
        ata_io_base = old_io;
        ata_control_base = old_control;
        ata_drive_select = old_drive;
        ata_context_release();
        return result;
    }
    if (lba > 0x0FFFFFFF || count > UINT8_MAX ||
        lba + count > 0x10000000ull)
        return -1;
    ata_context_acquire();
    uint16_t old_io = ata_io_base;
    uint16_t old_control = ata_control_base;
    uint8_t old_drive = ata_drive_select;
    ata_io_base = context->io_base;
    ata_control_base = context->control_base;
    ata_drive_select = context->drive;
    int result = ata_read_sectors((uint32_t)lba, (uint8_t)count, buffer);
    ata_io_base = old_io;
    ata_control_base = old_control;
    ata_drive_select = old_drive;
    ata_context_release();
    return result;
}

static int ata_block_refresh(block_device_t *device) {
    ata_block_context_t *context = device->context;
    if (!context->atapi)
        return 0;
    uint8_t cdb[12] = {0x25};
    uint8_t capacity[8];
    ata_context_acquire();
    uint16_t old_io = ata_io_base;
    uint16_t old_control = ata_control_base;
    uint8_t old_drive = ata_drive_select;
    ata_io_base = context->io_base;
    ata_control_base = context->control_base;
    ata_drive_select = context->drive;
    ata_acquire();
    outb(ATA_PRIMARY_IO + ATA_REG_DRIVE, 0xA0 | (ata_drive_select << 4));
    ata_400ns_delay();
    int result = ata_atapi_packet(cdb, capacity, sizeof(capacity));
    ata_release();
    ata_io_base = old_io;
    ata_control_base = old_control;
    ata_drive_select = old_drive;
    ata_context_release();

    uint64_t count = 0;
    if (result == 0) {
        uint32_t last_lba = ((uint32_t)capacity[0] << 24) |
                            ((uint32_t)capacity[1] << 16) |
                            ((uint32_t)capacity[2] << 8) | capacity[3];
        uint32_t block_size = ((uint32_t)capacity[4] << 24) |
                              ((uint32_t)capacity[5] << 16) |
                              ((uint32_t)capacity[6] << 8) | capacity[7];
        if (last_lba != UINT32_MAX && block_size == 2048)
            count = (uint64_t)last_lba + 1;
    }
    int changed = count != device->sector_count;
    device->sector_count = count;
    return changed;
}

static int ata_block_write(block_device_t *device, uint64_t lba,
                           uint32_t count, const void *buffer) {
    ata_block_context_t *context = device->context;
    if (context->atapi)
        return -1;
    if (lba > 0x0FFFFFFF || count > UINT8_MAX ||
        lba + count > 0x10000000ull)
        return -1;
    ata_context_acquire();
    uint16_t old_io = ata_io_base;
    uint16_t old_control = ata_control_base;
    uint8_t old_drive = ata_drive_select;
    ata_io_base = context->io_base;
    ata_control_base = context->control_base;
    ata_drive_select = context->drive;
    int result = ata_write_sectors((uint32_t)lba, (uint8_t)count, buffer);
    ata_io_base = old_io;
    ata_control_base = old_control;
    ata_drive_select = old_drive;
    ata_context_release();
    return result;
}

block_device_t *ata_block_device(void) {
    block_device_t *optical = 0;
    for (uint32_t i = 0; i < 4; i++) {
        if (ata_registered[i] && !ata_contexts[i].atapi)
            return &ata_blocks[i];
        if (ata_registered[i] && !optical)
            optical = &ata_blocks[i];
    }
    return optical;
}

static void ata_acquire(void) {
    while (__sync_lock_test_and_set(&ata_driver_lock, 1)) {
        task_yield();
    }
}

static void ata_release(void) {
    __sync_lock_release(&ata_driver_lock);
}

static inline int ata_can_yield(void) {
    uint32_t eflags;
    __asm__ volatile("pushfl\n\tpopl %0" : "=r"(eflags));
    return (eflags & (1 << 9)) != 0;
}

static inline void ata_poll_delay(uint32_t *spins) {
    if (((*spins)++ & 0x3F) == 0 && ata_can_yield()) {
        task_yield();
    } else {
        for (volatile int i = 0; i < 10; i++);
    }
}

static inline void ata_wait_bsy(void) {
    uint32_t spins = 0;
    while (inb(ATA_PRIMARY_IO + ATA_REG_STATUS) & ATA_SR_BSY) {
        ata_poll_delay(&spins);
    }
}

static int ata_wait_bsy_timeout(uint32_t timeout_ms) {
    uint32_t ticks = timeout_ms * 10000; // ~100us per tick
    uint32_t spins = 0;
    while (ticks-- > 0) {
        uint8_t status = inb(ATA_PRIMARY_IO + ATA_REG_STATUS);
        // Wait for BSY to clear and DRDY to be set for better compatibility with some controllers (e.g., PCem)
        if (!(status & ATA_SR_BSY) && (status & ATA_SR_DRDY)) return 0;
        ata_poll_delay(&spins);
    }
    return -1;
}

static inline void ata_wait_drq(void) {
    uint32_t spins = 0;
    while (!(inb(ATA_PRIMARY_IO + ATA_REG_STATUS) & ATA_SR_DRQ)) {
        ata_poll_delay(&spins);
    }
}

static int ata_wait_drq_timeout(uint32_t timeout_ms) {
    uint32_t ticks = timeout_ms * 10000;
    uint32_t spins = 0;
    while (ticks-- > 0) {
        uint8_t status = inb(ATA_PRIMARY_IO + ATA_REG_STATUS);
        if (status & ATA_SR_ERR) return -2;
        if (status & ATA_SR_DRQ) return 0;
        ata_poll_delay(&spins);
    }
    return -1;
}

static int ata_time_before(uint32_t a, uint32_t b) {
    return (int32_t)(a - b) < 0;
}

static int ata_wait_drq_deadline(uint32_t deadline) {
    uint32_t spins = 0;
    uint32_t polls = 0;
    while (ata_time_before(timer_get_ticks(), deadline) &&
           polls++ < ATA_POLL_LIMIT) {
        uint8_t status = inb(ATA_PRIMARY_IO + ATA_REG_STATUS);
        if (status == 0 || status == 0xFF)
            return -1;
        if (status & ATA_SR_ERR)
            return -1;
        if (status & ATA_SR_DRQ)
            return 0;
        ata_poll_delay(&spins);
    }
    return -1;
}

static inline void ata_400ns_delay(void) {
    for (int i = 0; i < 4; i++)
        inb(ATA_PRIMARY_CONTROL);
}

void ata_init(void) {
    ata_usb_mode = 0;
    ata_ahci_mode = 0;

    for (int channel = 0; channel < 2; channel++) {
        ata_io_base = channel ? 0x170 : 0x1F0;
        ata_control_base = channel ? 0x376 : 0x3F6;
        outb(ATA_PRIMARY_CONTROL, 0x02);
        ata_400ns_delay();
        outb(ATA_PRIMARY_CONTROL, 0x06);
        for (volatile int i = 0; i < 100000; i++);
        outb(ATA_PRIMARY_CONTROL, 0x02);
        for (volatile int i = 0; i < 4000000; i++);
        outb(ATA_PRIMARY_IO + ATA_REG_DRIVE, 0xA0);
        ata_400ns_delay();
        for (volatile int i = 0; i < 100000; i++);
    }
    ata_io_base = 0x1F0;
    ata_control_base = 0x3F6;
    ata_drive_select = 0;
}

void ata_use_usb(int enable) {
    ata_usb_mode = enable ? 1 : 0;
    if (ata_usb_mode)
        ata_ahci_mode = 0;
}

void ata_use_ahci(int enable) {
    ata_ahci_mode = (enable && ahci_ready()) ? 1 : 0;
    if (ata_ahci_mode)
        ata_usb_mode = 0;
}

static int ata_wait_not_busy(uint32_t deadline) {
    uint32_t spins = 0;
    uint32_t polls = 0;
    while (ata_time_before(timer_get_ticks(), deadline) &&
           polls++ < ATA_POLL_LIMIT) {
        uint8_t status = inb(ATA_PRIMARY_IO + ATA_REG_STATUS);
        if (status == 0 || status == 0xFF)
            return -1;
        if (!(status & ATA_SR_BSY))
            return 0;
        ata_poll_delay(&spins);
    }
    return -1;
}

static int ata_atapi_packet(const uint8_t cdb[12], void *buffer,
                            uint32_t length) {
    uint32_t freq = timer_get_frequency();
    uint32_t deadline = timer_get_ticks() + (freq ? freq : 100) * 10;
    if (!cdb || !buffer || !length || length > 0xFFFE ||
        ata_wait_not_busy(deadline) != 0)
        return -1;

    outb(ATA_PRIMARY_IO + ATA_REG_SECCOUNT, 0);
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_MID, (uint8_t)length);
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_HI, (uint8_t)(length >> 8));
    outb(ATA_PRIMARY_IO + ATA_REG_COMMAND, ATA_CMD_PACKET);
    if (ata_wait_not_busy(deadline) != 0 ||
        ata_wait_drq_deadline(deadline) != 0)
        return -1;

    for (int i = 0; i < 12; i += 2)
        outw(ATA_PRIMARY_IO + ATA_REG_DATA,
             (uint16_t)cdb[i] | ((uint16_t)cdb[i + 1] << 8));

    uint32_t transferred = 0;
    while (ata_time_before(timer_get_ticks(), deadline)) {
        if (ata_wait_not_busy(deadline) != 0)
            return -1;
        uint8_t status = inb(ATA_PRIMARY_IO + ATA_REG_STATUS);
        if (status & ATA_SR_ERR)
            return -1;
        if (!(status & ATA_SR_DRQ))
            break;
        uint8_t reason = inb(ATA_PRIMARY_IO + ATA_REG_SECCOUNT);
        uint32_t bytes = inb(ATA_PRIMARY_IO + ATA_REG_LBA_MID) |
                         ((uint32_t)inb(ATA_PRIMARY_IO + ATA_REG_LBA_HI) << 8);
        if ((reason & 0x03) != 0x02 || !bytes ||
            bytes > length - transferred || (bytes & 1))
            return -1;
        uint8_t *dst = (uint8_t *)buffer + transferred;
        for (uint32_t i = 0; i < bytes; i += 2) {
            uint16_t word = inw(ATA_PRIMARY_IO + ATA_REG_DATA);
            dst[i] = (uint8_t)word;
            dst[i + 1] = (uint8_t)(word >> 8);
        }
        transferred += bytes;
    }
    return transferred == length ? 0 : -1;
}

static int ata_atapi_read(uint64_t lba, uint32_t count,
                          uint32_t sector_size, void *buffer) {
    if (!buffer || sector_size != 2048)
        return -1;
    uint8_t *dst = buffer;
    while (count) {
        uint32_t blocks = count > 31 ? 31 : count;
        uint8_t cdb[12] = {0xA8, 0};
        cdb[2] = (uint8_t)(lba >> 24);
        cdb[3] = (uint8_t)(lba >> 16);
        cdb[4] = (uint8_t)(lba >> 8);
        cdb[5] = (uint8_t)lba;
        cdb[6] = (uint8_t)(blocks >> 24);
        cdb[7] = (uint8_t)(blocks >> 16);
        cdb[8] = (uint8_t)(blocks >> 8);
        cdb[9] = (uint8_t)blocks;
        uint32_t bytes = blocks * sector_size;
        if (ata_atapi_packet(cdb, dst, bytes) != 0)
            return -1;
        dst += bytes;
        lba += blocks;
        count -= blocks;
    }
    return 0;
}

static int ata_identify_current(uint32_t *out_sector_count,
                                uint8_t *out_atapi) {
    uint32_t freq = timer_get_frequency();
    uint32_t deadline = timer_get_ticks() + (freq ? freq : 100) * 5;
    uint32_t flags;
    int restore_cli = 0;
    int result = -1;
    uint16_t identify[256];
    uint8_t atapi = 0;

    __asm__ volatile ("pushfl; popl %0" : "=r"(flags));
    if (!(flags & 0x200)) {
        __asm__ volatile ("sti");
        restore_cli = 1;
    }

    ata_acquire();
    outb(ATA_PRIMARY_IO + ATA_REG_DRIVE, 0xA0 | (ata_drive_select << 4));
    ata_400ns_delay();

    for (volatile int i = 0; i < 10000; i++);

    if (ata_wait_not_busy(deadline) != 0)
        goto done;

    outb(ATA_PRIMARY_IO + ATA_REG_SECCOUNT, 0);
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_LO, 0);
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_MID, 0);
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_HI, 0);

    outb(ATA_PRIMARY_IO + ATA_REG_COMMAND, ATA_CMD_IDENTIFY);
    ata_400ns_delay();

    uint8_t status = inb(ATA_PRIMARY_IO + ATA_REG_STATUS);
    if (status == 0 || status == 0xFF)
        goto done;

    if (ata_wait_not_busy(deadline) != 0)
        goto done;

    uint8_t lbamid = inb(ATA_PRIMARY_IO + ATA_REG_LBA_MID);
    uint8_t lbahi = inb(ATA_PRIMARY_IO + ATA_REG_LBA_HI);
    if ((lbamid == 0x14 && lbahi == 0xEB) ||
        (lbamid == 0x69 && lbahi == 0x96)) {
        atapi = 1;
        outb(ATA_PRIMARY_IO + ATA_REG_COMMAND, ATA_CMD_IDENTIFY_PACKET);
        if (ata_wait_not_busy(deadline) != 0 ||
            ata_wait_drq_deadline(deadline) != 0)
            goto done;
    } else if (lbamid != 0 || lbahi != 0 ||
               ata_wait_drq_deadline(deadline) != 0) {
        goto done;
    }

    for (int i = 0; i < 256; i++) {
        identify[i] = inw(ATA_PRIMARY_IO + ATA_REG_DATA);
    }
    if (atapi) {
        uint8_t capacity_cdb[12] = {0x25};
        uint8_t capacity[8] = {0xFF, 0xFF, 0xFF, 0xFF};
        if (ata_atapi_packet(capacity_cdb, capacity, sizeof(capacity)) != 0)
            capacity[0] = capacity[1] = capacity[2] = capacity[3] = 0xFF;
        uint32_t last_lba = ((uint32_t)capacity[0] << 24) |
                            ((uint32_t)capacity[1] << 16) |
                            ((uint32_t)capacity[2] << 8) | capacity[3];
        uint32_t block_size = ((uint32_t)capacity[4] << 24) |
                              ((uint32_t)capacity[5] << 16) |
                              ((uint32_t)capacity[6] << 8) | capacity[7];
        // An empty drive still registers so a disc can be inserted later
        *out_sector_count = (last_lba == UINT32_MAX || block_size != 2048) ?
                            0 : last_lba + 1;
    } else {
        *out_sector_count = (uint32_t)identify[60] |
                            ((uint32_t)identify[61] << 16);
        if (!*out_sector_count)
            *out_sector_count = (uint32_t)identify[1] * identify[3] *
                                identify[6];
    }
    *out_atapi = atapi;
    result = (atapi || *out_sector_count) ? 0 : -1;
done:
    ata_release();
    if (restore_cli) __asm__ volatile ("cli");
    return result;
}

int ata_identify(void) {
    int found = 0;
    for (uint32_t i = 0; i < 4; i++) {
        uint16_t old_io = ata_io_base;
        uint16_t old_control = ata_control_base;
        uint8_t old_drive = ata_drive_select;
        uint32_t sector_count = 0;
        uint8_t is_atapi = 0;
        ata_io_base = ata_contexts[i].io_base;
        ata_control_base = ata_contexts[i].control_base;
        ata_drive_select = ata_contexts[i].drive;
        int identified = ata_identify_current(&sector_count, &is_atapi);
        ata_io_base = old_io;
        ata_control_base = old_control;
        ata_drive_select = old_drive;
        if (identified != 0)
            continue;
        if (!is_atapi && sector_count > 0x10000000u)
            sector_count = 0x10000000u;

        block_device_t *device = &ata_blocks[i];
        ata_contexts[i].atapi = is_atapi;
        if (is_atapi) {
            device->name[0] = 'C';
            device->name[1] = 'D';
            device->name[2] = (char)('0' + i);
            device->name[3] = '\0';
        } else {
            device->name[0] = 'P';
            device->name[1] = 'A';
            device->name[2] = 'T';
            device->name[3] = 'A';
            device->name[4] = (char)('0' + i);
            device->name[5] = '\0';
        }
        device->sector_count = sector_count;
        device->sector_size = is_atapi ? 2048 : ATA_SECTOR_SIZE;
        device->flags = is_atapi ?
                        BLOCK_FLAG_REMOVABLE | BLOCK_FLAG_READ_ONLY |
                        BLOCK_FLAG_OPTICAL : 0;
        device->context = &ata_contexts[i];
        device->read = ata_block_read;
        device->write = is_atapi ? 0 : ata_block_write;
        device->refresh = is_atapi ? ata_block_refresh : 0;
        if (block_register(device) >= 0) {
            ata_registered[i] = 1;
            found = 1;
        }
    }
    ata_io_base = 0x1F0;
    ata_control_base = 0x3F6;
    ata_drive_select = 0;
    return found ? 0 : -1;
}


int ata_read_sectors(uint32_t lba, uint8_t sector_count, void *buffer) {
    if (!buffer || sector_count == 0) {
        return -1;
    }

    if (ata_usb_mode) {
        ata_acquire();
        int result = usb_read_sectors(lba, sector_count, buffer);
        ata_release();
        return result;
    }

    if (ata_ahci_mode) {
        ata_acquire();
        int result = ahci_read_sectors(lba, sector_count, buffer);
        ata_release();
        return result;
    }

    // Basic sanity check - reject obviously invalid LBAs
    if (lba > 0x0FFFFFFF) {
        return -1;
    }

    ata_acquire();

    // A previously selected absent drive reads status 0, so select first
    outb(ATA_PRIMARY_IO + ATA_REG_DRIVE, 0xA0 | (ata_drive_select << 4));
    ata_400ns_delay();

    if (ata_wait_bsy_timeout(5000) != 0) {
        ata_release();
        return -1;
    }

    // Select drive and wait for it to be ready
    outb(ATA_PRIMARY_IO + ATA_REG_DRIVE, 0xE0 |
         (ata_drive_select << 4) | ((lba >> 24) & 0x0F));
    ata_400ns_delay();

    // Wait for drive selection to take effect
    for (volatile int i = 0; i < 1000; i++);

    // Wait for BSY to clear after drive selection
    if (ata_wait_bsy_timeout(5000) != 0) {
        ata_release();
        return -1;
    }

    outb(ATA_PRIMARY_IO + ATA_REG_SECCOUNT, sector_count);
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_LO, (uint8_t)lba);
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_MID, (uint8_t)(lba >> 8));
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_HI, (uint8_t)(lba >> 16));
    outb(ATA_PRIMARY_IO + ATA_REG_COMMAND, ATA_CMD_READ_PIO);

    uint16_t *buf = (uint16_t*)buffer;
    
    for (int s = 0; s < sector_count; s++) {
        if (ata_wait_bsy_timeout(5000) != 0) {
            ata_release();
            return -1;
        }
        
        int drq_result = ata_wait_drq_timeout(5000);
        if (drq_result != 0) {
            ata_release();
            return -1;
        }
        
        for (int i = 0; i < 256; i++) {
            buf[s * 256 + i] = inw(ATA_PRIMARY_IO + ATA_REG_DATA);
        }
        
        ata_400ns_delay();
    }
    
    ata_release();
    return 0;
}
int ata_write_sectors(uint32_t lba, uint8_t sector_count, const void *buffer) {
    if (!buffer || sector_count == 0) return -1;

    if (ata_usb_mode) {
        ata_acquire();
        int result = usb_write_sectors(lba, sector_count, buffer);
        ata_release();
        return result;
    }

    if (ata_ahci_mode) {
        ata_acquire();
        int result = ahci_write_sectors(lba, sector_count, buffer);
        ata_release();
        return result;
    }

    ata_acquire();

    outb(ATA_PRIMARY_IO + ATA_REG_DRIVE, 0xA0 | (ata_drive_select << 4));
    ata_400ns_delay();

    if (ata_wait_bsy_timeout(5000) != 0) {
        /* brief backoff and one retry */
        for (volatile int d = 0; d < 50000; d++);
        if (ata_wait_bsy_timeout(1000) != 0) {
            ata_release();
            return -1;
        }
    }

    // Safer drive select sequence: select master then reselect with LBA bits (improves compatibility with some controllers/emulators)
    outb(ATA_PRIMARY_IO + ATA_REG_DRIVE,
         0xA0 | (ata_drive_select << 4));
    ata_400ns_delay();
    for (volatile int i = 0; i < 10000; i++);

    outb(ATA_PRIMARY_IO + ATA_REG_DRIVE, 0xE0 |
         (ata_drive_select << 4) | ((lba >> 24) & 0x0F));
    ata_400ns_delay();

    // Wait for drive selection to take effect
    for (volatile int i = 0; i < 5000; i++);

    // Wait for BSY to clear after drive selection; allow a backoff/retry
    if (ata_wait_bsy_timeout(10000) != 0) {
        for (volatile int d = 0; d < 100000; d++);
        if (ata_wait_bsy_timeout(2000) != 0) {
            ata_release();
            return -1;
        }
    }

    outb(ATA_PRIMARY_IO + ATA_REG_SECCOUNT, sector_count);
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_LO, (uint8_t)lba);
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_MID, (uint8_t)(lba >> 8));
    outb(ATA_PRIMARY_IO + ATA_REG_LBA_HI, (uint8_t)(lba >> 16));
    outb(ATA_PRIMARY_IO + ATA_REG_COMMAND, ATA_CMD_WRITE_PIO);
    
    const uint16_t *buf = (const uint16_t*)buffer;
    
    for (int s = 0; s < sector_count; s++) {
        if (ata_wait_bsy_timeout(5000) != 0) {
            ata_release();
            return -1;
        }
        
        int drq_result = ata_wait_drq_timeout(5000);
        if (drq_result != 0) {
            ata_release();
            return -1;
        }
        
        for (int i = 0; i < 256; i++) {
            outw(ATA_PRIMARY_IO + ATA_REG_DATA, buf[s * 256 + i]);
        }
        
        ata_400ns_delay();

        /* Read status to detect errors and ensure controller accepted the sector */
        uint8_t status_after = inb(ATA_PRIMARY_IO + ATA_REG_STATUS);
        if (status_after & ATA_SR_ERR) {
            ata_release();
            return -1;
        }

        /* Some controllers (notably in PCem) may require waiting for DRQ to clear before continuing */
        uint32_t inner_ticks = 50000;
        while (inner_ticks-- > 0) {
            uint8_t st = inb(ATA_PRIMARY_IO + ATA_REG_STATUS);
            if (!(st & ATA_SR_DRQ)) break;
            for (volatile int ii = 0; ii < 10; ii++);
        }

        /* As an added safety, ensure BSY cleared before next sector/command */
        if (ata_wait_bsy_timeout(5000) != 0) {
            ata_release();
            return -1;
        }
    }

    /* Only attempt cache flush if we believe it's supported. If we detect
     * that the controller returns ERR for flush (common in PCem), mark it
     * unsupported for the rest of the boot to avoid noisy loops. */
    if (ata_flush_supported) {
        outb(ATA_PRIMARY_IO + ATA_REG_COMMAND, 0xE7);
        if (ata_wait_bsy_timeout(5000) != 0) {
        /* small delay and retry flush once */
        for (volatile int d = 0; d < 50000; d++);
        outb(ATA_PRIMARY_IO + ATA_REG_COMMAND, 0xE7);
        if (ata_wait_bsy_timeout(2000) != 0) {
            /* Mark flush unsupported to avoid future failures */
            ata_flush_supported = 0;
        }
    }

        /* Check for errors after cache flush. If we get ERR, disable flush
         * going forward (but don't fail the write) because some emulators
         * report ERR while data is actually written. */
        if (inb(ATA_PRIMARY_IO + ATA_REG_STATUS) & ATA_SR_ERR) {
            /* Disable flush going forward for compatibility */
            ata_flush_supported = 0;
        }
    }

    /* Don't treat flush errors as fatal; assume sector writes succeeded if
     * ata_write_sectors returned success earlier. */
    ata_release();
    return 0;
}
