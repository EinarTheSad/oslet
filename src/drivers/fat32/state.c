#include "private.h"
#include "../../task/timer.h"

fat32_volume_t volumes[FAT32_MAX_VOLUMES];
fat32_file_t open_files[FAT32_MAX_OPEN_FILES];
char current_dir[FAT32_MAX_PATH] = "C:/";
static volatile int fat32_lock = 0;
uint8_t fat_dirty[FAT32_MAX_VOLUMES];
uint32_t last_alloc[FAT32_MAX_VOLUMES];

void fat32_acquire(void) {
    while (__sync_lock_test_and_set(&fat32_lock, 1)) {
        task_yield();
    }
}

static uint32_t checked_in_op;

void fat32_release(void) {
    checked_in_op = 0;
    __sync_lock_release(&fat32_lock);
}

static block_device_t *removable[26];
static uint8_t media_probe[26][2048];
static uint8_t media_sector[2048];
static uint32_t media_checked_at[26];
static uint8_t media_checked[26];

static fat32_volume_t *find_volume(uint8_t drive) {
    for (int i = 0; i < FAT32_MAX_VOLUMES; i++) {
        if (volumes[i].mounted && volumes[i].drive_letter == drive)
            return &volumes[i];
    }
    return NULL;
}

void fat32_bind_removable(uint8_t drive, block_device_t *device) {
    if (drive >= 'A' && drive <= 'Z')
        removable[drive - 'A'] = device;
}

static void drop_volume(fat32_volume_t *vol) {
    for (int i = 0; i < FAT32_MAX_OPEN_FILES; i++) {
        if (open_files[i].in_use && open_files[i].drive == vol->drive_letter)
            open_files[i].in_use = 0;
    }
    if (vol->fat_cache) {
        kfree(vol->fat_cache);
        vol->fat_cache = NULL;
    }
    int idx = volume_index(vol);
    if (idx >= 0) fat_dirty[idx] = 0;
    vol->mounted = 0;
}

// Like DOS, media are checked on access; called with the FAT lock held
static void refresh_removable(uint8_t drive) {
    static int busy;
    int n = drive - 'A';
    block_device_t *device = removable[n];
    // Only inside an operation, and once per operation, so the volume
    // cannot be swapped out from under it
    if (busy || !device || !fat32_lock || (checked_in_op & (1u << n)))
        return;
    checked_in_op |= 1u << n;
    // One operation calls get_volume many times; check once per burst
    uint32_t freq = timer_get_frequency();
    if (media_checked[n] &&
        timer_get_ticks() - media_checked_at[n] < (freq ? freq : 100))
        return;
    busy = 1;

    fat32_volume_t *vol = find_volume(drive);
    int changed = device->refresh ? device->refresh(device) : 0;
    uint32_t size = device->sector_size <= sizeof(media_sector) ?
                    device->sector_size : 0;
    uint64_t probe_lba = (device->flags & BLOCK_FLAG_OPTICAL) ? 16 : 0;
    int present = size && block_read(device, probe_lba, 1, media_sector) == 0;
    if (vol && !media_checked[n] && present && !changed)
        memcpy_s(media_probe[n], media_sector, size);
    else if (vol && (!present ||
             (changed && (device->flags & BLOCK_FLAG_OPTICAL)) ||
             memcmp_s(media_sector, media_probe[n], size) != 0)) {
        drop_volume(vol);
        vol = NULL;
    }
    if (!vol && present &&
        fat32_mount_auto_device(drive, device) == 0)
        memcpy_s(media_probe[n], media_sector, size);
    media_checked[n] = 1;
    media_checked_at[n] = timer_get_ticks();
    busy = 0;
}

fat32_volume_t* get_volume(uint8_t drive) {
    if (drive >= 'A' && drive <= 'Z')
        refresh_removable(drive);
    return find_volume(drive);
}

uint32_t fat32_drive_mask(void) {
    uint32_t mask = 0;
    fat32_acquire();
    for (int i = 0; i < 26; i++) {
        if (removable[i])
            mask |= 1u << i;
    }
    for (int i = 0; i < FAT32_MAX_VOLUMES; i++) {
        uint8_t letter = volumes[i].drive_letter;
        if (volumes[i].mounted && letter >= 'A' && letter <= 'Z')
            mask |= 1u << (letter - 'A');
    }
    fat32_release();
    return mask;
}

int volume_index(fat32_volume_t *vol) {
    ptrdiff_t idx = vol - volumes;
    if (idx < 0 || idx >= FAT32_MAX_VOLUMES) return -1;
    return (int)idx;
}
