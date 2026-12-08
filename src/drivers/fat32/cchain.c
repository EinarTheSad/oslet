#include "private.h"

static uint32_t cluster_to_lba(fat32_volume_t *vol, uint32_t cluster) {
    return vol->first_data_sector + (cluster - 2) * vol->sectors_per_cluster;
}

uint32_t fat_end_marker(const fat32_volume_t *vol) {
    if (vol->filesystem_type == FAT32_FORMAT_FAT12) return 0x0FF8;
    if (vol->filesystem_type == FAT32_FORMAT_FAT16) return 0xFFF8;
    return FAT32_EOC;
}

int fat_is_end(const fat32_volume_t *vol, uint32_t cluster) {
    return cluster >= fat_end_marker(vol);
}

int fat_data_cluster_valid(const fat32_volume_t *vol, uint32_t cluster) {
    return vol && cluster >= 2 && cluster - 2 < vol->data_clusters;
}

int fat_directory_cluster_valid(const fat32_volume_t *vol, uint32_t cluster) {
    if (fat_data_cluster_valid(vol, cluster))
        return 1;
    if (!vol || vol->filesystem_type == FAT32_FORMAT_FAT32 ||
        cluster < FAT_ROOT_CLUSTER_BASE)
        return 0;
    uint32_t root_clusters = (vol->root_dir_sectors +
                              vol->sectors_per_cluster - 1) /
                             vol->sectors_per_cluster;
    return cluster - FAT_ROOT_CLUSTER_BASE < root_clusters;
}

uint32_t fat_directory_entry_count(const fat32_volume_t *vol, uint32_t cluster) {
    if (!vol || !vol->bytes_per_sector || !vol->sectors_per_cluster)
        return 0;
    uint32_t entries_per_cluster =
        (vol->sectors_per_cluster * vol->bytes_per_sector) / 32;
    if (vol->filesystem_type == FAT32_FORMAT_FAT32 ||
        cluster < FAT_ROOT_CLUSTER_BASE)
        return entries_per_cluster;
    uint64_t first_entry = (uint64_t)(cluster - FAT_ROOT_CLUSTER_BASE) *
                           entries_per_cluster;
    if (first_entry >= vol->root_entries) return 0;
    uint32_t remaining = vol->root_entries - (uint32_t)first_entry;
    return remaining < entries_per_cluster ? remaining : entries_per_cluster;
}

static uint32_t fat_entry_count(const fat32_volume_t *vol) {
    if (!vol) return 0;
    if (vol->filesystem_type == FAT32_FORMAT_FAT12)
        return (uint32_t)(((uint64_t)vol->fat_cache_size * 2) / 3);
    if (vol->filesystem_type == FAT32_FORMAT_FAT16)
        return vol->fat_cache_size / 2;
    return vol->fat_cache_size / 4;
}

uint32_t get_next_cluster(fat32_volume_t *vol, uint32_t cluster) {
    if (!vol) return FAT32_EOC;
    if (vol->filesystem_type != FAT32_FORMAT_FAT32 &&
        cluster >= FAT_ROOT_CLUSTER_BASE) {
        uint32_t root_clusters = (vol->root_dir_sectors +
                                  vol->sectors_per_cluster - 1) /
                                 vol->sectors_per_cluster;
        if (cluster - FAT_ROOT_CLUSTER_BASE + 1 < root_clusters)
            return cluster + 1;
        return fat_end_marker(vol);
    }
    if (!vol->fat_cache) return FAT32_EOC;
    if (!fat_data_cluster_valid(vol, cluster)) return fat_end_marker(vol);
    uint32_t entries = fat_entry_count(vol);
    if (cluster >= entries) return FAT32_EOC;
    if (vol->filesystem_type == FAT32_FORMAT_FAT12) {
        uint32_t offset = cluster + cluster / 2;
        if (offset + 1 >= vol->fat_cache_size) return fat_end_marker(vol);
        uint32_t val = vol->fat_cache[offset] |
                       ((uint32_t)vol->fat_cache[offset + 1] << 8);
        val = cluster & 1 ? val >> 4 : val & 0x0FFF;
        return val >= 0x0FF8 ? fat_end_marker(vol) : val;
    }
    if (vol->filesystem_type == FAT32_FORMAT_FAT16) {
        uint16_t val;
        memcpy_s(&val, vol->fat_cache + cluster * 2, 2);
        return val >= 0xFFF8 ? fat_end_marker(vol) : val;
    }
    uint32_t val;
    memcpy_s(&val, vol->fat_cache + cluster * 4, 4);
    val &= 0x0FFFFFFF;
    return val >= FAT32_EOC ? FAT32_EOC : val;
}

void set_next_cluster(fat32_volume_t *vol, uint32_t cluster, uint32_t value) {
    if (!vol->fat_cache || !fat_data_cluster_valid(vol, cluster)) return;
    uint32_t entries = fat_entry_count(vol);
    if (cluster >= entries) return;

    if (vol->filesystem_type == FAT32_FORMAT_FAT12) {
        uint32_t offset = cluster + cluster / 2;
        if (offset + 1 >= vol->fat_cache_size) return;
        uint16_t cur = vol->fat_cache[offset] |
                       ((uint16_t)vol->fat_cache[offset + 1] << 8);
        uint16_t val = (uint16_t)(value >= fat_end_marker(vol) ?
                                  0x0FFF : value);
        cur = cluster & 1 ? (uint16_t)((cur & 0x000F) | (val << 4)) :
                            (uint16_t)((cur & 0xF000) | (val & 0x0FFF));
        vol->fat_cache[offset] = (uint8_t)cur;
        vol->fat_cache[offset + 1] = (uint8_t)(cur >> 8);
    } else if (vol->filesystem_type == FAT32_FORMAT_FAT16) {
        uint16_t val = (uint16_t)(value >= fat_end_marker(vol) ?
                                  0xFFFF : value);
        memcpy_s(vol->fat_cache + cluster * 2, &val, 2);
    } else {
        uint32_t cur;
        memcpy_s(&cur, vol->fat_cache + cluster * 4, 4);
        uint32_t newval = (cur & 0xF0000000) | (value & 0x0FFFFFFF);
        memcpy_s(vol->fat_cache + cluster * 4, &newval, 4);
    }
    
    int idx = volume_index(vol);
    if (idx >= 0) fat_dirty[idx] = 1;
}

uint32_t alloc_cluster(fat32_volume_t *vol) {
    if (!vol->fat_cache) return 0;
    uint32_t entries = vol->data_clusters + 2;
    if (entries > fat_entry_count(vol))
        entries = fat_entry_count(vol);
    if (entries <= 2) return 0;
    
    int idx = volume_index(vol);
    uint32_t start = (idx >= 0 && last_alloc[idx] >= 2 && last_alloc[idx] < entries) 
                     ? last_alloc[idx] + 1 : 2;
    if (start >= entries) start = 2;
    
    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t cur = start; cur < entries; cur++) {
            if (get_next_cluster(vol, cur) == 0) {
                set_next_cluster(vol, cur, fat_end_marker(vol));
                if (idx >= 0) last_alloc[idx] = cur;
                return cur;
            }
        }
        start = 2;
    }
    return 0;
}
void free_cluster_chain(fat32_volume_t *vol, uint32_t start) {
    if (!vol->fat_cache || !fat_data_cluster_valid(vol, start)) return;
    uint32_t entries = vol->data_clusters;
    uint32_t cluster = start;
    uint32_t safety = 0;
    
    size_t cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    uint8_t *zero_buf = kmalloc(cluster_size);
    if (zero_buf) {
        memset_s(zero_buf, 0, cluster_size);
    }
    
    while (fat_data_cluster_valid(vol, cluster) && safety < entries) {
        uint32_t next = get_next_cluster(vol, cluster);
        
        if (zero_buf) {
            if (write_cluster(vol, cluster, zero_buf) != 0) {
                printf("Failed to clear cluster %u\n", cluster);
            }
        }
        
        set_next_cluster(vol, cluster, 0);
        cluster = next;
        safety++;
    }
    
    if (zero_buf) {
        kfree(zero_buf);
    }
}

int sync_fat(fat32_volume_t *vol) {
    if (!vol->fat_cache) return -1;
    int idx = volume_index(vol);
    if (idx >= 0 && !fat_dirty[idx]) return 0;
    
    uint32_t sectors = vol->sectors_per_fat;
    uint32_t bps = vol->bytes_per_sector;
    if (bps == 0) return -1;
    
    for (uint8_t copy = 0; copy < vol->num_fats; copy++) {
        uint32_t base = vol->first_fat_sector + copy * vol->sectors_per_fat;
        for (uint32_t i = 0; i < sectors; i++) {
            if (block_write(vol->device, base + i, 1,
                            vol->fat_cache + i * bps) != 0)
                return -1;
        }
    }
    
    if (idx >= 0) fat_dirty[idx] = 0;
    return 0;
}
int read_cluster(fat32_volume_t *vol, uint32_t cluster, void *buffer) {
    if (!buffer || !fat_directory_cluster_valid(vol, cluster)) return -1;
    uint32_t cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    if (vol->filesystem_type != FAT32_FORMAT_FAT32 &&
        cluster >= FAT_ROOT_CLUSTER_BASE) {
        uint32_t root_offset = (cluster - FAT_ROOT_CLUSTER_BASE) *
                               vol->sectors_per_cluster;
        uint32_t sectors = vol->root_dir_sectors - root_offset;
        if (sectors > vol->sectors_per_cluster)
            sectors = vol->sectors_per_cluster;
        memset_s(buffer, 0, cluster_size);
        for (uint32_t i = 0; i < sectors; i++) {
            if (block_read(vol->device, vol->root_sector + root_offset + i, 1,
                           (uint8_t *)buffer + i * vol->bytes_per_sector) != 0)
                return -1;
        }
        return 0;
    }
    if (vol->first_data_sector > UINT32_MAX - (cluster - 2) * vol->sectors_per_cluster)
        return -1;
    uint32_t lba = cluster_to_lba(vol, cluster);
    for (uint32_t i = 0; i < vol->sectors_per_cluster; i++) {
        if (block_read(vol->device, lba + i, 1,
                       (uint8_t*)buffer + i * vol->bytes_per_sector) != 0) {
            return -1;
        }
    }
    return 0;
}
int write_cluster(fat32_volume_t *vol, uint32_t cluster, const void *buffer) {
    if (!buffer || !fat_directory_cluster_valid(vol, cluster)) return -1;
    if (vol->filesystem_type != FAT32_FORMAT_FAT32 &&
        cluster >= FAT_ROOT_CLUSTER_BASE) {
        uint32_t root_offset = (cluster - FAT_ROOT_CLUSTER_BASE) *
                               vol->sectors_per_cluster;
        uint32_t sectors = vol->root_dir_sectors - root_offset;
        if (sectors > vol->sectors_per_cluster)
            sectors = vol->sectors_per_cluster;
        for (uint32_t i = 0; i < sectors; i++) {
            if (block_write(vol->device, vol->root_sector + root_offset + i, 1,
                            (const uint8_t *)buffer + i * vol->bytes_per_sector) != 0)
                return -1;
        }
        return 0;
    }
    if (vol->first_data_sector > UINT32_MAX - (cluster - 2) * vol->sectors_per_cluster)
        return -1;
    uint32_t lba = cluster_to_lba(vol, cluster);

    for (uint32_t i = 0; i < vol->sectors_per_cluster; i++) {
        int attempts = 0;
        int res = -1;
        const uint8_t *buf_ptr = (const uint8_t*)buffer + i * vol->bytes_per_sector;
        while (attempts < 3) {
            res = block_write(vol->device, lba + i, 1, buf_ptr);
            if (res == 0) break;

            /* small delay before retry to allow controller to recover */
            for (volatile int d = 0; d < 50000; d++);
            attempts++;
        }

        if (res != 0) {
            return -1;
        }
    }
    return 0;
}
