#include "private.h"

static int dirop_cluster_valid(const fat32_volume_t *vol, uint32_t cluster) {
    return fat_directory_cluster_valid(vol, cluster);
}

static int dirop_dot_entry(const fat32_direntry_t *entry, int parent) {
    if (!entry || !(entry->attr & FAT_ATTR_DIRECTORY) || entry->name[0] != '.')
        return 0;
    if (entry->name[1] != (parent ? '.' : ' ')) return 0;
    for (int i = 2; i < 11; i++) {
        if (entry->name[i] != ' ') return 0;
    }
    return 1;
}

static int directory_parent(fat32_volume_t *vol, uint32_t cluster,
                             uint32_t *parent) {
    size_t cluster_size;
    uint8_t *buffer;
    fat32_direntry_t *entries;
    if (!vol || !parent || !dirop_cluster_valid(vol, cluster) ||
        vol->sectors_per_cluster == 0 || vol->bytes_per_sector == 0 ||
        vol->sectors_per_cluster > UINT32_MAX / vol->bytes_per_sector)
        return -1;
    cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    if (cluster_size < 2 * sizeof(fat32_direntry_t)) return -1;
    buffer = kmalloc(cluster_size);
    if (!buffer) return -1;
    if (read_cluster(vol, cluster, buffer) != 0) {
        kfree(buffer);
        return -1;
    }
    entries = (fat32_direntry_t*)buffer;
    if (!dirop_dot_entry(&entries[1], 1)) {
        kfree(buffer);
        return -1;
    }
    *parent = ((uint32_t)entries[1].first_cluster_high << 16) |
              entries[1].first_cluster_low;
    if (*parent == 0) *parent = vol->root_cluster;
    if (!dirop_cluster_valid(vol, *parent)) {
        kfree(buffer);
        return -1;
    }
    kfree(buffer);
    return 0;
}

static int directory_contains(fat32_volume_t *vol, uint32_t directory,
                               uint32_t target) {
    uint32_t current = directory;
    for (uint32_t count = 0; count <= vol->data_clusters; count++) {
        if (current == target) return 1;
        if (current == vol->root_cluster) return 0;
        if (directory_parent(vol, current, &current) != 0) return -1;
    }
    return -1;
}

static int update_directory_parent(fat32_volume_t *vol, uint32_t directory,
                                    uint32_t parent) {
    size_t cluster_size;
    uint8_t *buffer;
    fat32_direntry_t *entries;
    if (!dirop_cluster_valid(vol, directory) || !dirop_cluster_valid(vol, parent) ||
        vol->sectors_per_cluster == 0 || vol->bytes_per_sector == 0 ||
        vol->sectors_per_cluster > UINT32_MAX / vol->bytes_per_sector)
        return -1;
    cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    if (cluster_size < 2 * sizeof(fat32_direntry_t)) return -1;
    buffer = kmalloc(cluster_size);
    if (!buffer) return -1;
    if (read_cluster(vol, directory, buffer) != 0) {
        kfree(buffer);
        return -1;
    }
    entries = (fat32_direntry_t*)buffer;
    if (!dirop_dot_entry(&entries[0], 0) || !dirop_dot_entry(&entries[1], 1)) {
        kfree(buffer);
        return -1;
    }
    uint32_t stored_parent = vol->filesystem_type != FAT32_FORMAT_FAT32 &&
                             parent == vol->root_cluster ? 0 : parent;
    entries[1].first_cluster_high = (uint16_t)(stored_parent >> 16);
    entries[1].first_cluster_low = (uint16_t)stored_parent;
    int result = write_cluster(vol, directory, buffer);
    kfree(buffer);
    return result;
}

static int fat32_list_dir_unlocked(const char *path, fat32_dirent_t *entries, int max_entries,
                                   uint32_t offset) {
    if (!entries || max_entries <= 0) return -1;

    uint8_t drive;
    char rest[FAT32_MAX_PATH];
    if (parse_path(path, &drive, rest, sizeof(rest)) != 0) return -1;

    fat32_volume_t *vol = get_volume(drive);
    if (!vol) return -1;
    if (vol->filesystem_type == FAT32_FORMAT_ISO9660)
        return iso9660_list_dir(vol, rest, entries, max_entries, offset);

    uint32_t dir_cluster;
    char filename[FAT32_MAX_PATH];
    if (navigate_path(vol, rest, &dir_cluster, filename) != 0) return -1;

    if (strcmp_s(filename, ".") == 0 || strcmp_s(filename, "..") == 0) {
        size_t len = strlen_s(rest);
        if (len + 1 >= sizeof(rest)) return -1;
        rest[len] = '/';
        rest[len + 1] = '\0';
        if (navigate_path(vol, rest, &dir_cluster, filename) != 0) return -1;
    }

    if (filename[0] != '\0') {
        fat32_direntry_t entry;
        if (find_in_dir(vol, dir_cluster, filename, &entry, NULL, NULL) != 0) return -1;
        if (!(entry.attr & FAT_ATTR_DIRECTORY)) return -1;
        dir_cluster = ((uint32_t)entry.first_cluster_high << 16) | entry.first_cluster_low;
        if (dir_cluster == 0) dir_cluster = vol->root_cluster;
    }

    if (!dirop_cluster_valid(vol, dir_cluster) || !vol->bytes_per_sector ||
        !vol->sectors_per_cluster ||
        vol->sectors_per_cluster > UINT32_MAX / vol->bytes_per_sector) return -1;
    size_t cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    if (cluster_size < sizeof(fat32_direntry_t)) return -1;
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf) return -1;

    int count = 0;
    uint32_t cluster = dir_cluster;
    uint32_t traversed = 0;
    lfn_state_t lfn = {0};
    
    uint32_t max_clusters = vol->data_clusters +
        (vol->root_dir_sectors + vol->sectors_per_cluster - 1) /
        vol->sectors_per_cluster;
    while (!fat_is_end(vol, cluster) && count < max_entries) {
        if (!dirop_cluster_valid(vol, cluster) || traversed++ >= max_clusters) {
            kfree(cluster_buf);
            return -1;
        }
        if (read_cluster(vol, cluster, cluster_buf) != 0) {
            kfree(cluster_buf);
            return -1;
        }
        
        fat32_direntry_t *dir_entries = (fat32_direntry_t*)cluster_buf;
        uint32_t entries_count = fat_directory_entry_count(vol, cluster);
        
        for (uint32_t i = 0; i < entries_count && count < max_entries; i++) {
            if (count >= max_entries) break;

            if (dir_entries[i].name[0] == 0x00) {
                kfree(cluster_buf);
                return count;
            }
            
            if ((uint8_t)dir_entries[i].name[0] == 0xE5) {
                lfn.valid = 0;
                continue;
            }
            
            if (dir_entries[i].attr == FAT_ATTR_LFN) {
                lfn_add(&lfn, (const lfn_entry_t*)&dir_entries[i]);
                continue;
            }
            
            if (dir_entries[i].attr & FAT_ATTR_VOLUME_ID) {
                lfn.valid = 0;
                continue;
            }
            
            if (dirop_dot_entry(&dir_entries[i], 0) || dirop_dot_entry(&dir_entries[i], 1)) {
                lfn.valid = 0;
                continue;
            }

            if (offset) {
                offset--;
                lfn.valid = 0;
                continue;
            }
            
            memset_s(entries[count].name, 0, sizeof(entries[count].name));
            
            const char *long_name = lfn_name(&lfn, dir_entries[i].name);
            if (long_name) {
                strcpy_s(entries[count].name, long_name, sizeof(entries[count].name));
            } else {
                int j = 0;
                int name_end = 7;
                while (name_end >= 0 && dir_entries[i].name[name_end] == ' ') name_end--;
                
                for (int k = 0; k <= name_end; k++) {
                    entries[count].name[j++] = dir_entries[i].name[k];
                }
                
                if (dir_entries[i].name[8] != ' ') {
                    entries[count].name[j++] = '.';
                    int ext_end = 10;
                    while (ext_end >= 8 && dir_entries[i].name[ext_end] == ' ') ext_end--;
                    
                    for (int k = 8; k <= ext_end; k++) {
                        entries[count].name[j++] = dir_entries[i].name[k];
                    }
                }
                entries[count].name[j] = '\0';
            }
            
            entries[count].size = dir_entries[i].file_size;
            entries[count].first_cluster = ((uint32_t)dir_entries[i].first_cluster_high << 16) |
                                          dir_entries[i].first_cluster_low;
            entries[count].mtime = dir_entries[i].modified_time;
            entries[count].mdate = dir_entries[i].modified_date;
            entries[count].is_directory = (dir_entries[i].attr & FAT_ATTR_DIRECTORY) ? 1 : 0;
            entries[count].attr = dir_entries[i].attr;
            count++;
            lfn.valid = 0;
        }
        
        if (count < max_entries) cluster = get_next_cluster(vol, cluster);
    }
    
    kfree(cluster_buf);
    return count;
}

static int fat32_mkdir_unlocked(const char *path) {
    if (!path) return -1;
    
    uint8_t drive;
    char rest[FAT32_MAX_PATH];
    if (parse_path(path, &drive, rest, sizeof(rest)) != 0) return -1;
    
    fat32_volume_t *vol = get_volume(drive);
    if (!vol) return -1;
    
    uint32_t dir_cluster;
    char dirname[FAT32_MAX_PATH];
    if (navigate_path(vol, rest, &dir_cluster, dirname) != 0) return -1;
    
    if (dirname[0] == '\0') return -1;
    
    fat32_direntry_t tmp;
    if (find_in_dir(vol, dir_cluster, dirname, &tmp, NULL, NULL) == 0) return -1;
    
    uint32_t new_cluster = alloc_cluster(vol);
    if (new_cluster == 0) return -1;
    
    if (add_dir_entry(vol, dir_cluster, dirname, new_cluster, 0, FAT_ATTR_DIRECTORY) != 0) {
        free_cluster_chain(vol, new_cluster);
        return -1;
    }
    
    size_t cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf) {
        free_cluster_chain(vol, new_cluster);
        return -1;
    }
    
    memset_s(cluster_buf, 0, cluster_size);
    fat32_direntry_t *entries = (fat32_direntry_t*)cluster_buf;
    
    memset_s(entries[0].name, ' ', 11);
    entries[0].name[0] = '.';
    entries[0].attr = FAT_ATTR_DIRECTORY;
    entries[0].first_cluster_high = (uint16_t)(new_cluster >> 16);
    entries[0].first_cluster_low = (uint16_t)(new_cluster & 0xFFFF);
    entries[0].file_size = 0;
    
    memset_s(entries[1].name, ' ', 11);
    entries[1].name[0] = '.';
    entries[1].name[1] = '.';
    entries[1].attr = FAT_ATTR_DIRECTORY;
    uint32_t parent_cluster = vol->filesystem_type != FAT32_FORMAT_FAT32 &&
                              dir_cluster == vol->root_cluster ? 0 :
                              dir_cluster;
    entries[1].first_cluster_high = (uint16_t)(parent_cluster >> 16);
    entries[1].first_cluster_low = (uint16_t)(parent_cluster & 0xFFFF);
    entries[1].file_size = 0;
    
    if (write_cluster(vol, new_cluster, cluster_buf) != 0) {
        kfree(cluster_buf);
        free_cluster_chain(vol, new_cluster);
        return -1;
    }
    
    kfree(cluster_buf);
    return sync_fat(vol);
}

static int fat32_rmdir_unlocked(const char *path) {
    if (!path) return -1;
    
    uint8_t drive;
    char rest[FAT32_MAX_PATH];
    if (parse_path(path, &drive, rest, sizeof(rest)) != 0) return -1;
    
    fat32_volume_t *vol = get_volume(drive);
    if (!vol) return -1;
    
    uint32_t dir_cluster;
    char dirname[FAT32_MAX_PATH];
    if (navigate_path(vol, rest, &dir_cluster, dirname) != 0) return -1;
    
    if (dirname[0] == '\0') return -1;
    
    fat32_direntry_t entry;
    if (find_in_dir(vol, dir_cluster, dirname, &entry, NULL, NULL) != 0) return -1;
    if (!(entry.attr & FAT_ATTR_DIRECTORY)) return -1;
    
    uint32_t target_cluster = ((uint32_t)entry.first_cluster_high << 16) | entry.first_cluster_low;
    if (!fat_data_cluster_valid(vol, target_cluster)) return -1;
    
    size_t cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf) return -1;
    
    uint32_t count = cluster_size / 32;
    uint32_t cluster = target_cluster;
    uint32_t traversed = 0;
    while (!fat_is_end(vol, cluster)) {
        if (!fat_data_cluster_valid(vol, cluster) ||
            traversed++ >= vol->data_clusters) {
            kfree(cluster_buf);
            return -1;
        }
        if (read_cluster(vol, cluster, cluster_buf) != 0) {
            kfree(cluster_buf);
            return -1;
        }
        fat32_direntry_t *entries = (fat32_direntry_t*)cluster_buf;
        for (uint32_t i = 0; i < count; i++) {
            if (entries[i].name[0] == 0x00 ||
                (uint8_t)entries[i].name[0] == 0xE5 ||
                entries[i].attr == FAT_ATTR_LFN) continue;

            int is_dot = dirop_dot_entry(&entries[i], 0);
            int is_dotdot = dirop_dot_entry(&entries[i], 1);
            if (is_dot || is_dotdot) {
                if (!is_dot && !is_dotdot) {
                    kfree(cluster_buf);
                    return -1;
                }
                continue;
            }

            {
                kfree(cluster_buf);
                return -1;
            }
        }
        cluster = get_next_cluster(vol, cluster);
        if (!fat_is_end(vol, cluster) &&
            !fat_data_cluster_valid(vol, cluster)) {
            kfree(cluster_buf);
            return -1;
        }
    }
    
    kfree(cluster_buf);
    
    if (remove_dir_entry(vol, dir_cluster, dirname) != 0) return -1;
    
    free_cluster_chain(vol, target_cluster);
    return sync_fat(vol);
}

static int fat32_unlink_unlocked(const char *path) {
    if (!path) return -1;
    
    uint8_t drive;
    char rest[FAT32_MAX_PATH];
    if (parse_path(path, &drive, rest, sizeof(rest)) != 0) return -1;
    
    fat32_volume_t *vol = get_volume(drive);
    if (!vol) return -1;
    
    uint32_t dir_cluster;
    char filename[FAT32_MAX_PATH];
    if (navigate_path(vol, rest, &dir_cluster, filename) != 0) return -1;
    
    if (filename[0] == '\0') return -1;
    
    fat32_direntry_t entry;
    if (find_in_dir(vol, dir_cluster, filename, &entry, NULL, NULL) != 0) return -1;
    if (entry.attr & FAT_ATTR_DIRECTORY) return -1;
    
    uint32_t first_cluster = ((uint32_t)entry.first_cluster_high << 16) | entry.first_cluster_low;
    
    if (remove_dir_entry(vol, dir_cluster, filename) != 0) return -1;
    
    if (first_cluster >= 2) free_cluster_chain(vol, first_cluster);
    
    return sync_fat(vol);
}

static int fat32_rename_unlocked(const char *oldpath, const char *newpath) {
    if (!oldpath || !newpath) return -1;
    
    uint8_t old_drive, new_drive;
    char old_rest[FAT32_MAX_PATH], new_rest[FAT32_MAX_PATH];
    
    if (parse_path(oldpath, &old_drive, old_rest, sizeof(old_rest)) != 0) return -1;
    if (parse_path(newpath, &new_drive, new_rest, sizeof(new_rest)) != 0) return -1;
    
    /* Both paths must be on the same drive */
    if (old_drive != new_drive) return -1;
    
    fat32_volume_t *vol = get_volume(old_drive);
    if (!vol) return -1;
    
    /* Parse old path to get directory and filename */
    uint32_t old_dir_cluster;
    char old_filename[FAT32_MAX_PATH];
    if (navigate_path(vol, old_rest, &old_dir_cluster, old_filename) != 0) return -1;
    if (old_filename[0] == '\0') return -1;
    
    /* Parse new path to get directory and filename */
    uint32_t new_dir_cluster;
    char new_filename[FAT32_MAX_PATH];
    if (navigate_path(vol, new_rest, &new_dir_cluster, new_filename) != 0) return -1;
    if (new_filename[0] == '\0') return -1;
    
    /* Find old entry and get all its information */
    fat32_direntry_t old_entry;
    uint32_t entry_cluster, entry_offset;
    if (find_in_dir(vol, old_dir_cluster, old_filename, &old_entry, &entry_cluster, &entry_offset) != 0) return -1;
    
    /* Get file/directory information from old entry */
    uint32_t first_cluster = ((uint32_t)old_entry.first_cluster_high << 16) | old_entry.first_cluster_low;
    uint32_t file_size = old_entry.file_size;
    uint8_t attr = old_entry.attr;
    
    /* Check if destination already exists */
    fat32_direntry_t dummy;
    if (find_in_dir(vol, new_dir_cluster, new_filename, &dummy, NULL, NULL) == 0) {
        return -1;  /* Destination already exists */
    }
    
    /* Case 1: Same directory rename - update entry in place */
    if (old_dir_cluster == new_dir_cluster) {
        size_t cluster_size = vol->sectors_per_cluster * vol->bytes_per_sector;
        uint8_t *cluster_buf = kmalloc(cluster_size);
        if (!cluster_buf) return -1;
        
        if (read_cluster(vol, entry_cluster, cluster_buf) != 0) {
            kfree(cluster_buf);
            return -1;
        }
        
        fat32_direntry_t *entries = (fat32_direntry_t*)cluster_buf;
        uint32_t entry_idx = entry_offset / 32;
        
        /* Determine if new filename requires LFN entries */
        char new_83name[11];
        parse_filename(new_filename, new_83name);
        
        int new_needs_lfn = 0;
        int name_len = strlen_s(new_filename);
        for (int i = 0; i < name_len; i++) {
            if (new_filename[i] == ' ' || (uint8_t)new_filename[i] > 127) {
                new_needs_lfn = 1;
                break;
            }
        }
        
        if (!new_needs_lfn) {
            char *dot = NULL;
            for (int i = 0; new_filename[i]; i++) {
                if (new_filename[i] == '.') {
                    dot = (char*)&new_filename[i];
                    break;
                }
            }
            int base_len = dot ? (int)(dot - new_filename) : name_len;
            int ext_len = dot ? (name_len - base_len - 1) : 0;
            if (base_len > 8 || ext_len > 3) new_needs_lfn = 1;
        }
        
        if (new_needs_lfn) {
            /* Complex case: need to remove old entry and add new with LFN */
            kfree(cluster_buf);
            
            /* Remove old entry */
            if (remove_dir_entry(vol, old_dir_cluster, old_filename) != 0) return -1;
            
            /* Add new entry with same cluster and size */
            if (add_dir_entry(vol, new_dir_cluster, new_filename, first_cluster, file_size, attr) != 0) {
                /* Try to restore old entry on failure */
                add_dir_entry(vol, old_dir_cluster, old_filename, first_cluster, file_size, attr);
                return -1;
            }
            
            return sync_fat(vol);
        }
        
        /* Simple 8.3 rename: just update the name in place */
        memcpy_s(entries[entry_idx].name, new_83name, 11);
        
        /* Update modification time */
        rtc_time_t rtc;
        rtc_read_time(&rtc);
        entries[entry_idx].modified_time = rtc_to_fat_time(&rtc);
        entries[entry_idx].modified_date = rtc_to_fat_date(&rtc);
        
        if (write_cluster(vol, entry_cluster, cluster_buf) != 0) {
            kfree(cluster_buf);
            return -1;
        }
        
        kfree(cluster_buf);
        return sync_fat(vol);
    }
    
    /* Case 2: Different directory - move entry */
    if (attr & FAT_ATTR_DIRECTORY) {
        int descendant = directory_contains(vol, new_dir_cluster, first_cluster);
        if (descendant != 0) return -1;
    }

    /* Create new entry in destination directory */
    if (add_dir_entry(vol, new_dir_cluster, new_filename, first_cluster, file_size, attr) != 0) {
        return -1;
    }

    if ((attr & FAT_ATTR_DIRECTORY) &&
        update_directory_parent(vol, first_cluster, new_dir_cluster) != 0) {
        remove_dir_entry(vol, new_dir_cluster, new_filename);
        return -1;
    }
    
    /* Remove old entry */
    if (remove_dir_entry(vol, old_dir_cluster, old_filename) != 0) {
        /* Try to remove the newly created entry if we fail to remove old one */
        remove_dir_entry(vol, new_dir_cluster, new_filename);
        if (attr & FAT_ATTR_DIRECTORY)
            update_directory_parent(vol, first_cluster, old_dir_cluster);
        return -1;
    }
    
    return sync_fat(vol);
}

static int fat32_stat_unlocked(const char *path, fat32_dirent_t *entry) {
    if (!path || !entry) return -1;
    
    uint8_t drive;
    char rest[FAT32_MAX_PATH];
    if (parse_path(path, &drive, rest, sizeof(rest)) != 0) return -1;
    
    fat32_volume_t *vol = get_volume(drive);
    if (!vol) return -1;
    if (vol->filesystem_type == FAT32_FORMAT_ISO9660)
        return iso9660_lookup(vol, rest, entry);

    size_t len = strlen_s(rest);
    int trailing_slash = len > 0 && rest[len - 1] == '/';
    while (len > 0 && rest[len - 1] == '/') rest[--len] = '\0';
    
    uint32_t dir_cluster;
    char filename[FAT32_MAX_PATH];
    int result = navigate_path(vol, rest, &dir_cluster, filename);
    if (result != 0) return result;

    if (strcmp_s(filename, ".") == 0 || strcmp_s(filename, "..") == 0) {
        if (len + 1 >= sizeof(rest)) return -1;
        rest[len] = '/';
        rest[len + 1] = '\0';
        result = navigate_path(vol, rest, &dir_cluster, filename);
        if (result != 0) return result;
    }
    
    if (filename[0] == '\0') {
        strcpy_s(entry->name, "/", sizeof(entry->name));
        entry->size = 0;
        entry->first_cluster = dir_cluster;
        entry->mtime = 0;
        entry->mdate = 0;
        entry->is_directory = 1;
        entry->attr = FAT_ATTR_DIRECTORY;
        return 0;
    }
    
    fat32_direntry_t raw_entry;
    result = find_in_dir(vol, dir_cluster, filename, &raw_entry, NULL, NULL);
    if (result != 0) return result;
    if (trailing_slash && !(raw_entry.attr & FAT_ATTR_DIRECTORY)) return -1;
    
    strcpy_s(entry->name, filename, sizeof(entry->name));
    entry->size = raw_entry.file_size;
    entry->first_cluster = ((uint32_t)raw_entry.first_cluster_high << 16) | raw_entry.first_cluster_low;
    entry->mtime = raw_entry.modified_time;
    entry->mdate = raw_entry.modified_date;
    entry->is_directory = (raw_entry.attr & FAT_ATTR_DIRECTORY) ? 1 : 0;
    entry->attr = raw_entry.attr;
    return 0;
}

static char* fat32_getcwd_unlocked(char *buf, size_t size) {
    if (!buf || size == 0) return NULL;
    task_t *task = task_get_current();
    if (task) strcpy_s(buf, task->cwd, size);
    else strcpy_s(buf, current_dir, size);
    return buf;
}

static int fat32_chdir_unlocked(const char *path) {
    if (!path) return -1;
    
    uint8_t drive;
    char rest[FAT32_MAX_PATH];
    if (parse_path(path, &drive, rest, sizeof(rest)) != 0) return -1;
    
    fat32_volume_t *vol = get_volume(drive);
    if (!vol) return -1;
    if (vol->filesystem_type == FAT32_FORMAT_ISO9660) {
        fat32_dirent_t entry;
        if (iso9660_lookup(vol, rest, &entry) != 0 || !entry.is_directory)
            return -1;
    } else {
        uint32_t dir_cluster;
        char dirname[FAT32_MAX_PATH];
        if (navigate_path(vol, rest, &dir_cluster, dirname) != 0) return -1;

        if (dirname[0] != '\0') {
            fat32_direntry_t entry;
            if (find_in_dir(vol, dir_cluster, dirname, &entry, NULL, NULL) != 0)
                return -1;
            if (!(entry.attr & FAT_ATTR_DIRECTORY)) return -1;
        }
    }
    
    task_t *task = task_get_current();
    char *cwd = task ? task->cwd : current_dir;
    cwd[0] = drive;
    cwd[1] = ':';
    cwd[2] = '/';
    
    if (rest[0] == '\0' || strcmp_s(rest, "/") == 0) {
        cwd[3] = '\0';
    } else {
        size_t rest_len = strlen_s(rest);
        if (rest_len + 4 >= TASK_CWD_SIZE) return -1;
        memcpy_s(cwd + 3, rest, rest_len + 1);
        size_t len = strlen_s(cwd);
        if (len > 0 && cwd[len-1] != '/') {
            if (len < TASK_CWD_SIZE - 1) {
                cwd[len] = '/';
                cwd[len+1] = '\0';
            }
        }
    }
    
    return 0;
}

int fat32_list_dir(const char *path, fat32_dirent_t *entries, int max_entries) {
    fat32_acquire();
    int ret = fat32_list_dir_unlocked(path, entries, max_entries, 0);
    fat32_release();
    return ret;
}

int fat32_list_dir_at(const char *path, fat32_dirent_t *entries, int max_entries, uint32_t offset) {
    fat32_acquire();
    int ret = fat32_list_dir_unlocked(path, entries, max_entries, offset);
    fat32_release();
    return ret;
}

static int fat32_path_writable(const char *path) {
    uint8_t drive;
    char rest[FAT32_MAX_PATH];
    if (parse_path(path, &drive, rest, sizeof(rest)) != 0)
        return 0;
    fat32_volume_t *vol = get_volume(drive);
    return vol && vol->filesystem_type != FAT32_FORMAT_ISO9660 && vol->device &&
           !(vol->device->flags & BLOCK_FLAG_READ_ONLY);
}

int fat32_mkdir(const char *path) {
    fat32_acquire();
    int ret = fat32_path_writable(path) ? fat32_mkdir_unlocked(path) : -1;
    fat32_release();
    return ret;
}

int fat32_rmdir(const char *path) {
    fat32_acquire();
    int ret = fat32_path_writable(path) ? fat32_rmdir_unlocked(path) : -1;
    fat32_release();
    return ret;
}

int fat32_unlink(const char *path) {
    fat32_acquire();
    int ret = fat32_path_writable(path) ? fat32_unlink_unlocked(path) : -1;
    fat32_release();
    return ret;
}

int fat32_rename(const char *oldpath, const char *newpath) {
    fat32_acquire();
    int ret = fat32_path_writable(oldpath) && fat32_path_writable(newpath) ?
              fat32_rename_unlocked(oldpath, newpath) : -1;
    fat32_release();
    return ret;
}

int fat32_stat(const char *path, fat32_dirent_t *entry) {
    fat32_acquire();
    int ret = fat32_stat_unlocked(path, entry);
    fat32_release();
    return ret;
}

char* fat32_getcwd(char *buf, size_t size) {
    fat32_acquire();
    char *ret = fat32_getcwd_unlocked(buf, size);
    fat32_release();
    return ret;
}

int fat32_chdir(const char *path) {
    fat32_acquire();
    int ret = fat32_chdir_unlocked(path);
    fat32_release();
    return ret;
}
