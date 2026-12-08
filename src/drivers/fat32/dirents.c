#include "private.h"

static void set_lfn_char(lfn_entry_t *lfn, int index, uint16_t value) {
    if (!lfn || index < 0 || index >= 13) return;
    if (index < 5) {
        lfn->name1[index] = value;
    } else if (index < 11) {
        lfn->name2[index - 5] = value;
    } else {
        lfn->name3[index - 11] = value;
    }
}

static void encode_lfn_entry(lfn_entry_t *lfn, const char *name,
                             int base, int name_len) {
    if (!lfn || !name) return;
    for (int i = 0; i < 13; i++) set_lfn_char(lfn, i, 0xFFFF);
    for (int i = 0; i < 13 && base + i < name_len; i++)
        set_lfn_char(lfn, i, (uint16_t)(uint8_t)name[base + i]);
    if (name_len - base < 13)
        set_lfn_char(lfn, name_len - base, 0);
}

int find_in_dir(fat32_volume_t *vol, uint32_t dir_cluster, const char *name, 
                       fat32_direntry_t *out, uint32_t *out_cluster, uint32_t *out_offset) {
    if (!vol || !name || !out || !vol->bytes_per_sector ||
        !vol->sectors_per_cluster ||
        vol->sectors_per_cluster > UINT32_MAX / vol->bytes_per_sector ||
        !fat_directory_cluster_valid(vol, dir_cluster)) return -1;
    char search[11];
    parse_filename(name, search);
    const char *dot = NULL;
    int dots = 0;
    size_t base_len = 0, ext_len = 0;
    for (const char *p = name; *p; p++) {
        if (*p == '.') {
            dot = p;
            dots++;
        }
    }
    if (dot) {
        base_len = (size_t)(dot - name);
        ext_len = strlen_s(dot + 1);
    } else {
        base_len = strlen_s(name);
    }
    int short_query = dots <= 1 && base_len <= 8 && ext_len <= 3;
    
    size_t cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    if (cluster_size < sizeof(fat32_direntry_t)) return -1;
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf) return -1;
    
    uint32_t cluster = dir_cluster;
    uint32_t traversed = 0;
    lfn_state_t lfn = {0};
    uint32_t max_clusters = vol->data_clusters +
        (vol->root_dir_sectors + vol->sectors_per_cluster - 1) /
        vol->sectors_per_cluster;
    while (!fat_is_end(vol, cluster)) {
        if (!fat_directory_cluster_valid(vol, cluster) ||
            traversed++ >= max_clusters) {
            kfree(cluster_buf);
            return -1;
        }
        if (read_cluster(vol, cluster, cluster_buf) != 0) {
            kfree(cluster_buf);
            return -1;
        }
        
        fat32_direntry_t *entries = (fat32_direntry_t*)cluster_buf;
        uint32_t count = fat_directory_entry_count(vol, cluster);
        for (uint32_t i = 0; i < count; i++) {
            if (entries[i].name[0] == 0x00) {
                kfree(cluster_buf);
                return FAT32_NOT_FOUND;
            }
            if ((uint8_t)entries[i].name[0] == 0xE5) {
                lfn.valid = 0;
                continue;
            }
            
            if (entries[i].attr == FAT_ATTR_LFN) {
                lfn_add(&lfn, (const lfn_entry_t*)&entries[i]);
                continue;
            }
            
            if (entries[i].attr & FAT_ATTR_VOLUME_ID) {
                lfn.valid = 0;
                continue;
            }
            
            const char *long_name = lfn_name(&lfn, entries[i].name);
            if (long_name && strcasecmp_s(long_name, name) == 0) {
                memcpy_s(out, &entries[i], sizeof(fat32_direntry_t));
                if (out_cluster) *out_cluster = cluster;
                if (out_offset) *out_offset = i * 32;
                kfree(cluster_buf);
                return 0;
            }
            
            int match = short_query;
            for (int j = 0; j < 11; j++) {
                char a = toupper_s(entries[i].name[j]);
                char b = toupper_s(search[j]);
                if (a != b) {
                    match = 0;
                    break;
                }
            }
            
            if (match) {
                memcpy_s(out, &entries[i], sizeof(fat32_direntry_t));
                if (out_cluster) *out_cluster = cluster;
                if (out_offset) *out_offset = i * 32;
                kfree(cluster_buf);
                return 0;
            }
            
            lfn.valid = 0;
        }
        
        cluster = get_next_cluster(vol, cluster);
    }
    
    kfree(cluster_buf);
    return FAT32_NOT_FOUND;
}

int add_dir_entry(fat32_volume_t *vol, uint32_t dir_cluster, const char *name, 
                        uint32_t first_cluster, uint32_t size, uint8_t attr) {
    char short_name[11];
    parse_filename(name, short_name);

    char alias[13];
    int alias_len = 0;
    for (int i = 0; i < 8 && short_name[i] != ' '; i++)
        alias[alias_len++] = short_name[i];
    if (short_name[8] != ' ') {
        alias[alias_len++] = '.';
        for (int i = 8; i < 11 && short_name[i] != ' '; i++)
            alias[alias_len++] = short_name[i];
    }
    alias[alias_len] = '\0';
    fat32_direntry_t existing;
    if (find_in_dir(vol, dir_cluster, alias, &existing, NULL, NULL) != FAT32_NOT_FOUND)
        return -1;
    
    int name_len = strlen_s(name);
    int needs_lfn = 0;
    
    for (int i = 0; i < name_len; i++) {
        if (name[i] == ' ' || (uint8_t)name[i] > 127) {
            needs_lfn = 1;
            break;
        }
    }
    
    int dot_count = 0;
    for (int i = 0; i < name_len; i++) {
        if (name[i] == '.') dot_count++;
    }
    if (dot_count > 1) needs_lfn = 1;
    
    if (!needs_lfn) {
        char *dot = NULL;
        for (int i = 0; name[i]; i++) {
            if (name[i] == '.') {
                dot = (char*)&name[i];
                break;
            }
        }
        
        int base_len = dot ? (int)(dot - name) : name_len;
        int ext_len = dot ? (name_len - base_len - 1) : 0;
        
        if (base_len > 8 || ext_len > 3) needs_lfn = 1;
    }
    
    int lfn_entries = needs_lfn ? ((name_len + 12) / 13) : 0;
    int total_entries = lfn_entries + 1;
    
    size_t cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf) return -1;
    
    uint32_t cluster = dir_cluster;
    uint32_t traversed = 0;
    uint32_t max_clusters = vol->data_clusters +
        (vol->root_dir_sectors + vol->sectors_per_cluster - 1) /
        vol->sectors_per_cluster;
    while (fat_directory_cluster_valid(vol, cluster) &&
           traversed++ < max_clusters) {
            if (read_cluster(vol, cluster, cluster_buf) != 0) {
                kfree(cluster_buf);
                return -1;
            }
        
        fat32_direntry_t *entries = (fat32_direntry_t*)cluster_buf;
        uint32_t count = fat_directory_entry_count(vol, cluster);
        int free_start = -1;
        int free_count = 0;
        
        for (uint32_t i = 0; i < count; i++) {
            if (entries[i].name[0] == 0x00 || (uint8_t)entries[i].name[0] == 0xE5) {
                if (free_start < 0) free_start = i;
                free_count++;
                if (free_count >= total_entries) break;
            } else {
                free_start = -1;
                free_count = 0;
            }
        }
        
        if (free_count >= total_entries) {
            uint8_t checksum = lfn_checksum(short_name);
            
            if (needs_lfn) {
                for (int lfn_idx = lfn_entries - 1; lfn_idx >= 0; lfn_idx--) {
                    lfn_entry_t *lfn = (lfn_entry_t*)&entries[free_start + (lfn_entries - 1 - lfn_idx)];
                    memset_s(lfn, 0, 32);
                    
                    lfn->order = (lfn_idx + 1) | (lfn_idx == lfn_entries - 1 ? 0x40 : 0);
                    lfn->attr = FAT_ATTR_LFN;
                    lfn->type = 0;
                    lfn->checksum = checksum;
                    lfn->first_cluster = 0;
                    
                    encode_lfn_entry(lfn, name, lfn_idx * 13, name_len);
                }
            }
            
            fat32_direntry_t *entry = &entries[free_start + lfn_entries];
            memset_s(entry, 0, 32);
            memcpy_s(entry->name, short_name, 11);
            entry->attr = attr;
            entry->first_cluster_high = (uint16_t)(first_cluster >> 16);
            entry->first_cluster_low = (uint16_t)(first_cluster & 0xFFFF);
            entry->file_size = size;

            /* Set creation and modification timestamps */
            uint16_t fat_time, fat_date;
            get_fat_timestamp(&fat_time, &fat_date);
            entry->created_time = fat_time;
            entry->created_date = fat_date;
            entry->modified_time = fat_time;
            entry->modified_date = fat_date;
            entry->accessed_date = fat_date;
            
            if (write_cluster(vol, cluster, cluster_buf) != 0) {
                kfree(cluster_buf);
                return -1;
            }

            kfree(cluster_buf);
            return 0;
        }
        
        uint32_t next = get_next_cluster(vol, cluster);
        if (fat_is_end(vol, next)) {
            if (vol->filesystem_type != FAT32_FORMAT_FAT32 &&
                cluster >= FAT_ROOT_CLUSTER_BASE) {
                kfree(cluster_buf);
                return -1;
            }
            uint32_t new_cluster = alloc_cluster(vol);
            if (new_cluster == 0) {
                kfree(cluster_buf);
                return -1;
            }
            
            set_next_cluster(vol, cluster, new_cluster);
            memset_s(cluster_buf, 0, cluster_size);
            if (write_cluster(vol, new_cluster, cluster_buf) != 0) {
                set_next_cluster(vol, cluster, fat_end_marker(vol));
                free_cluster_chain(vol, new_cluster);
                kfree(cluster_buf);
                return -1;
            }
            cluster = new_cluster;
        } else {
            cluster = next;
        }
    }
    
    kfree(cluster_buf);
    return -1;
}

int remove_dir_entry(fat32_volume_t *vol, uint32_t dir_cluster, const char *name) {
    fat32_direntry_t entry;
    uint32_t cluster;
    uint32_t offset;
    
    if (find_in_dir(vol, dir_cluster, name, &entry, &cluster, &offset) != 0)
        return -1;
    
    size_t cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf) return -1;
    
    if (read_cluster(vol, cluster, cluster_buf) != 0) {
        kfree(cluster_buf);
        return -1;
    }
    
    fat32_direntry_t *entries = (fat32_direntry_t*)cluster_buf;
    uint32_t entry_idx = offset / 32;
    uint8_t checksum = lfn_checksum(entry.name);
    
    for (int i = (int)entry_idx - 1; i >= 0; i--) {
        if (entries[i].attr == FAT_ATTR_LFN) {
            lfn_entry_t *lfn = (lfn_entry_t*)&entries[i];
            if (lfn->checksum == checksum) {
                entries[i].name[0] = (char)0xE5;
            } else {
                break;
            }
        } else {
            break;
        }
    }
    
    entries[entry_idx].name[0] = (char)0xE5;
    
    if (write_cluster(vol, cluster, cluster_buf) != 0) {
        kfree(cluster_buf);
        return -1;
    }
    
    kfree(cluster_buf);
    return 0;
}
