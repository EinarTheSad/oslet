#include "private.h"

static int is_valid_fat_bpb(const uint8_t *sector);

void fat32_init(void) {
    memset_s(volumes, 0, sizeof(volumes));
    memset_s(open_files, 0, sizeof(open_files));
    memset_s(fat_dirty, 0, sizeof(fat_dirty));
    for (int i = 0; i < FAT32_MAX_VOLUMES; i++) last_alloc[i] = 2;
}

int fat32_mount_device(uint8_t drive_letter, block_device_t *device,
                       uint32_t start_lba) {
    if (!device || device->sector_size != 512) return -1;
    drive_letter = toupper_s(drive_letter);
    fat32_volume_t *vol = NULL;
    
    for (int i = 0; i < FAT32_MAX_VOLUMES; i++) {
        if (!volumes[i].mounted) {
            vol = &volumes[i];
            break;
        }
    }
    if (!vol) return -1;
    
    uint8_t *sector = kmalloc(512);
    if (!sector) return -1;
    
    if (block_read(device, start_lba, 1, sector) != 0) {
        kfree(sector);
        return -1;
    }
    
    fat32_bpb_t *bpb = (fat32_bpb_t*)sector;

    if (!is_valid_fat_bpb(sector)) {
        kfree(sector);
        return -1;
    }
    if (bpb->bytes_per_sector != device->sector_size) {
        kfree(sector);
        return -1;
    }
    uint32_t total_sectors = bpb->total_sectors_16 ? bpb->total_sectors_16 : bpb->total_sectors_32;
    if (start_lba >= device->sector_count) {
        kfree(sector);
        return -1;
    }
    uint32_t sectors_per_fat = bpb->sectors_per_fat_16 ?
                               bpb->sectors_per_fat_16 :
                               bpb->sectors_per_fat_32;
    uint32_t root_dir_sectors = ((uint32_t)bpb->root_entries * 32 +
                                 bpb->bytes_per_sector - 1) /
                                bpb->bytes_per_sector;
    uint64_t fat_end = (uint64_t)bpb->reserved_sectors +
                       (uint64_t)bpb->num_fats * sectors_per_fat;
    uint64_t data_start = fat_end + root_dir_sectors;
    if (data_start >= total_sectors || data_start > UINT32_MAX) {
        kfree(sector);
        return -1;
    }
    uint32_t data_clusters = (total_sectors - (uint32_t)data_start) / bpb->sectors_per_cluster;
    uint8_t filesystem_type =
        (!bpb->root_entries && !bpb->sectors_per_fat_16) ?
        FAT32_FORMAT_FAT32 :
        data_clusters < 4085 ? FAT32_FORMAT_FAT12 :
        data_clusters < 65525 ? FAT32_FORMAT_FAT16 : FAT32_FORMAT_FAT32;
    uint64_t fat_bytes = (uint64_t)sectors_per_fat * bpb->bytes_per_sector;
    uint64_t fat_entries = filesystem_type == FAT32_FORMAT_FAT12 ?
                           (fat_bytes * 2) / 3 :
                           filesystem_type == FAT32_FORMAT_FAT16 ?
                           fat_bytes / 2 : fat_bytes / 4;
    if (data_clusters == 0 ||
        (uint64_t)data_clusters + 2 > fat_entries ||
        (filesystem_type == FAT32_FORMAT_FAT32 &&
         (bpb->root_entries != 0 || bpb->sectors_per_fat_16 != 0 ||
          bpb->root_cluster < 2 || bpb->root_cluster - 2 >= data_clusters)) ||
        (filesystem_type != FAT32_FORMAT_FAT32 &&
         (!bpb->root_entries || !root_dir_sectors ||
          bpb->sectors_per_fat_16 == 0))) {
        kfree(sector);
        return -1;
    }
    
    vol->drive_letter = drive_letter;
    vol->device = device;
    vol->filesystem_type = filesystem_type;
    vol->bytes_per_sector = bpb->bytes_per_sector;
    vol->sectors_per_cluster = bpb->sectors_per_cluster;
    vol->num_fats = bpb->num_fats;
    vol->sectors_per_fat = sectors_per_fat;
    vol->root_cluster = filesystem_type == FAT32_FORMAT_FAT32 ?
                        bpb->root_cluster : FAT_ROOT_CLUSTER_BASE;
    vol->root_entries = bpb->root_entries;
    vol->root_dir_sectors = root_dir_sectors;
    if (start_lba > UINT32_MAX - (uint32_t)data_start) {
        kfree(sector);
        return -1;
    }
    vol->first_fat_sector = start_lba + bpb->reserved_sectors;
    vol->first_data_sector = start_lba + (uint32_t)data_start;
    vol->root_sector = start_lba + (uint32_t)fat_end;
    vol->total_sectors = total_sectors;
    vol->data_clusters = data_clusters;
    
    kfree(sector);
    
    if (vol->sectors_per_fat > UINT32_MAX / vol->bytes_per_sector) {
        vol->sectors_per_fat = 0;
        vol->mounted = 0;
        return -1;
    }
    vol->fat_cache_size = vol->sectors_per_fat * vol->bytes_per_sector;
    vol->fat_cache = kmalloc(vol->fat_cache_size);
    if (!vol->fat_cache) return -1;
    
    for (uint32_t i = 0; i < vol->sectors_per_fat; i++) {
        if (block_read(device, vol->first_fat_sector + i, 1,
                       vol->fat_cache + i * vol->bytes_per_sector) != 0) {
            kfree(vol->fat_cache);
            vol->fat_cache = NULL;
            return -1;
        }
    }
    
    int idx = volume_index(vol);
    if (idx >= 0) {
        fat_dirty[idx] = 0;
        last_alloc[idx] = 2;
    }
    
    vol->mounted = 1;
    return 0;
}

int fat32_mount_drive(uint8_t drive_letter, uint32_t start_lba) {
    return fat32_mount_device(drive_letter, block_device_at(0), start_lba);
}

int fat32_unmount_drive(uint8_t drive_letter) {
    fat32_volume_t *vol = get_volume(toupper_s(drive_letter));
    if (!vol) return -1;
    
    if (    vol->filesystem_type != FAT32_FORMAT_ISO9660 && sync_fat(vol) != 0)
        return -1;
    
    if (vol->fat_cache) {
        kfree(vol->fat_cache);
        vol->fat_cache = NULL;
    }
    
    vol->mounted = 0;
    int idx = volume_index(vol);
    if (idx >= 0) {
        fat_dirty[idx] = 0;
        last_alloc[idx] = 2;
    }
    return 0;
}
static int is_valid_fat_bpb(const uint8_t *sector) {
    if (!sector) return 0;

    if (sector[510] != 0x55 || sector[511] != 0xAA)
        return 0;

    if (sector[0] != 0xEB && sector[0] != 0xE9)
        return 0;

    const fat32_bpb_t *bpb = (const fat32_bpb_t*)sector;

    if (bpb->bytes_per_sector < 512 || bpb->bytes_per_sector > 4096 ||
        (bpb->bytes_per_sector & (bpb->bytes_per_sector - 1)) != 0)
        return 0;
    if (bpb->sectors_per_cluster == 0 || bpb->sectors_per_cluster > 128 ||
        (bpb->sectors_per_cluster & (bpb->sectors_per_cluster - 1)) != 0)
        return 0;
    if (bpb->reserved_sectors == 0 || bpb->num_fats == 0 ||
        bpb->num_fats > 2 ||
        (bpb->sectors_per_fat_16 == 0 &&
         bpb->sectors_per_fat_32 == 0))
        return 0;
    if (bpb->total_sectors_16 == 0 && bpb->total_sectors_32 == 0)
        return 0;

    return 1;
}

int find_fat32_partition_on_device(block_device_t *device,
                                   uint32_t *out_start_lba) {
    if (!out_start_lba) return -1;
    if (!device || device->sector_size != 512) return -1;

    uint8_t *sector = kmalloc(512);
    if (!sector) return -1;

    uint32_t boot_part = 0;

    if (boot_device != 0xFFFFFFFF) {
        uint32_t boot_drive = (boot_device >> 24) & 0xFF;
        if (boot_drive >= 0x80)
            boot_part = (boot_device >> 16) & 0xFF;
    }

    // Try reading the MBR/boot sector
    if (block_read(device, 0, 1, sector) != 0) {
        kfree(sector);
        return -1;
    }

    if (is_valid_fat_bpb(sector)) {
        *out_start_lba = 0;
        kfree(sector);
        return 0;
    }

    if (sector[510] != 0x55 || sector[511] != 0xAA) {
        kfree(sector);
        return -1;
    }

    mbr_partition_t *parts = (mbr_partition_t *)(sector + 446);

    if (boot_part > 0 && boot_part <= 4) {
        int idx = boot_part - 1;
        uint32_t p_lba = parts[idx].lba_first;
        uint32_t p_sectors = parts[idx].sectors_total;
        
        if (p_lba != 0 && p_sectors != 0) {
            if (block_read(device, p_lba, 1, sector) == 0) {
                if (is_valid_fat_bpb(sector)) {
                    *out_start_lba = p_lba;
                    kfree(sector);
                    return 0;
                }
            }
        }
    }

    for (int i = 0; i < 4; i++) {
        uint32_t p_lba = parts[i].lba_first;
        uint32_t p_sectors = parts[i].sectors_total;

        if (p_lba == 0 || p_sectors == 0)
            continue;

        if (block_read(device, p_lba, 1, sector) != 0)
            continue;

        if (is_valid_fat_bpb(sector)) {
            *out_start_lba = p_lba;
            kfree(sector);
            return 0;
        }
    }

    kfree(sector);
    return -1;
}

int find_fat32_partition(uint32_t *out_start_lba) {
    return find_fat32_partition_on_device(block_device_at(0), out_start_lba);
}

int fat32_mount_auto(uint8_t drive_letter) {
    return fat32_mount_auto_device(drive_letter, block_device_at(0));
}

int fat32_mount_auto_device(uint8_t drive_letter, block_device_t *device) {
    if (device && device->sector_size == 2048)
        return iso9660_mount(drive_letter, device);
    uint32_t start_lba;
    if (find_fat32_partition_on_device(device, &start_lba) != 0) {
        return -1;
    }
    return fat32_mount_device(drive_letter, device, start_lba);
}
