#include "private.h"

static int file_cluster_size(const fat32_volume_t *vol, uint32_t *size) {
    if (!vol || !size || vol->sectors_per_cluster == 0 ||
        vol->bytes_per_sector == 0 ||
        vol->sectors_per_cluster > UINT32_MAX / vol->bytes_per_sector) return -1;
    *size = vol->sectors_per_cluster * vol->bytes_per_sector;
    return *size ? 0 : -1;
}

static int file_cluster_valid(const fat32_volume_t *vol, uint32_t cluster) {
    return fat_is_end(vol, cluster) || fat_data_cluster_valid(vol, cluster);
}

fat32_file_t* fat32_open(const char *path, const char *mode) {
    if (!path || !mode) return NULL;

    fat32_acquire();

    uint8_t drive;
    char rest[FAT32_MAX_PATH];
    if (parse_path(path, &drive, rest, sizeof(rest)) != 0) {
        /* parse_path failed */
        fat32_release();
        return NULL;
    }
    (void)drive; (void)rest;

    fat32_volume_t *vol = get_volume(drive);
    if (!vol) {
        /* volume not found */
        fat32_release();
        return NULL;
    }
    if (mode[0] != 'r' && vol->device &&
        (vol->device->flags & BLOCK_FLAG_READ_ONLY)) {
        fat32_release();
        return NULL;
    }
    if (vol->filesystem_type == FAT32_FORMAT_ISO9660) {
        fat32_file_t *file = mode[0] == 'r' ? iso9660_open(vol, rest) : NULL;
        if (file) {
            file->path[0] = (char)drive;
            file->path[1] = ':';
            file->path[2] = '/';
            strcpy_s(file->path + 3, rest, sizeof(file->path) - 3);
        }
        fat32_release();
        return file;
    }

    fat32_file_t *file = NULL;
    for (int i = 0; i < FAT32_MAX_OPEN_FILES; i++) {
        if (!open_files[i].in_use) {
            file = &open_files[i];
            break;
        }
    }
    if (!file) {
        fat32_release();
        return NULL;
    }
    /* allocated open_files slot */

    uint32_t dir_cluster;
    char filename[FAT32_MAX_PATH];
    if (navigate_path(vol, rest, &dir_cluster, filename) != 0) {
        /* navigate_path failed */
        fat32_release();
        return NULL;
    }
    (void)dir_cluster; (void)filename;

    if (filename[0] == '\0') {
        fat32_release();
        return NULL;
    }

    fat32_direntry_t entry;
    int found = find_in_dir(vol, dir_cluster, filename, &entry, NULL, NULL);

    if ((mode[0] == 'r' && found != 0) ||
        (mode[0] != 'r' && mode[0] != 'w' && mode[0] != 'a' && mode[0] != 'x')) {
        fat32_release();
        return NULL;
    }

    if (mode[0] == 'x') {
        if (found != FAT32_NOT_FOUND || strcmp_s(filename, ".") == 0 ||
            strcmp_s(filename, "..") == 0 || strlen_s(rest) + 4 > sizeof(file->path) ||
            add_dir_entry(vol, dir_cluster, filename, 0, 0, FAT_ATTR_ARCHIVE) != 0) {
            fat32_release();
            return NULL;
        }
        if (sync_fat(vol) != 0) {
            fat32_release();
            return NULL;
        }
        file->first_cluster = 0;
        file->size = 0;
    } else if (mode[0] == 'w') {
        if (found != 0) {
            uint32_t new_cluster = alloc_cluster(vol);
            if (new_cluster == 0) {
                fat32_release();
                return NULL;
            }
            if (add_dir_entry(vol, dir_cluster, filename, new_cluster, 0, FAT_ATTR_ARCHIVE) != 0) {
                free_cluster_chain(vol, new_cluster);
                fat32_release();
                return NULL;
            }
            if (sync_fat(vol) != 0) {
                free_cluster_chain(vol, new_cluster);
                fat32_release();
                return NULL;
            }
            file->first_cluster = new_cluster;
            file->size = 0;
        } else {
            uint32_t first = ((uint32_t)entry.first_cluster_high << 16) | entry.first_cluster_low;
            uint32_t next = get_next_cluster(vol, first);
            if (!fat_is_end(vol, next)) {
                free_cluster_chain(vol, next);
                set_next_cluster(vol, first, fat_end_marker(vol));
            }
            if (sync_fat(vol) != 0) {
                fat32_release();
                return NULL;
            }
            file->first_cluster = first;
            file->size = 0;
        }
    } else if (mode[0] == 'a') {
        if (found != 0) {
            if (add_dir_entry(vol, dir_cluster, filename, 0, 0, FAT_ATTR_ARCHIVE) != 0) {
                fat32_release();
                return NULL;
            }
            file->first_cluster = 0;
            file->size = 0;
        } else {
            file->first_cluster = ((uint32_t)entry.first_cluster_high << 16) | entry.first_cluster_low;
            file->size = entry.file_size;
        }
    } else {
        file->first_cluster = ((uint32_t)entry.first_cluster_high << 16) | entry.first_cluster_low;
        file->size = entry.file_size;
    }

    file->current_cluster = file->first_cluster;
    file->position = mode[0] == 'a' ? file->size : 0;
    file->cluster_offset = 0;
    if (mode[0] == 'a' && file->size > 0) {
        uint32_t cluster_size;
        if (file_cluster_size(vol, &cluster_size) != 0 ||
            !file_cluster_valid(vol, file->current_cluster)) {
            fat32_release();
            return NULL;
        }
        uint32_t skip = file->size;
        while (skip >= cluster_size &&
               fat_data_cluster_valid(vol, file->current_cluster)) {
            file->current_cluster = get_next_cluster(vol, file->current_cluster);
            if (!file_cluster_valid(vol, file->current_cluster) && skip > cluster_size) {
                fat32_release();
                return NULL;
            }
            skip -= cluster_size;
        }
        if (skip >= cluster_size) {
            fat32_release();
            return NULL;
        }
        file->cluster_offset = skip;
    }
    file->in_use = 1;
    file->drive = drive;
    file->mode = mode[0] == 'x' ? 'w' : mode[0];
    if (mode[0] == 'x') {
        file->path[0] = drive;
        file->path[1] = ':';
        file->path[2] = '/';
        strcpy_s(file->path + 3, rest, sizeof(file->path) - 3);
    } else {
        strcpy_s(file->path, path, sizeof(file->path));
    }

    fat32_release();
    return file;
}

int fat32_read(fat32_file_t *file, void *buffer, size_t size) {
    if (!file || !file->in_use || !buffer) return -1;
    if (file->position >= file->size) return 0;
    
    fat32_acquire();
    
    fat32_volume_t *vol = get_volume(file->drive);
    if (!vol) {
        fat32_release();
        return -1;
    }
    if (file->is_iso9660) {
        int result = iso9660_read(file, buffer, size);
        fat32_release();
        return result;
    }
    
    size_t bytes_read = 0;
    size_t to_read = size;
    if (to_read > file->size - file->position)
        to_read = file->size - file->position;
    if (to_read > 0x7FFFFFFFUL) {
        fat32_release();
        return -1;
    }
    
    uint32_t cluster_size;
    if (file_cluster_size(vol, &cluster_size) != 0 ||
        file->cluster_offset >= cluster_size) {
        fat32_release();
        return -1;
    }
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf) {
        fat32_release();
        return -1;
    }
    
    while (to_read > 0 &&
           fat_data_cluster_valid(vol, file->current_cluster)) {
        if (file->cluster_offset == 0 && vol->bytes_per_sector == ATA_SECTOR_SIZE &&
            vol->sectors_per_cluster <= 128 && to_read >= cluster_size &&
            file_cluster_valid(vol, file->current_cluster)) {
            uint32_t limit = 128 / vol->sectors_per_cluster;
            size_t available_clusters = to_read / cluster_size;
            if (limit > available_clusters) limit = (uint32_t)available_clusters;
            uint32_t last = file->current_cluster;
            uint32_t count = 1;
            while (count < limit) {
                uint32_t next = get_next_cluster(vol, last);
                if (next != last + 1 || !file_cluster_valid(vol, next)) break;
                last = next;
                ++count;
            }
            uint32_t sectors = count * vol->sectors_per_cluster;
            uint64_t lba = (uint64_t)vol->first_data_sector +
                           (uint64_t)(file->current_cluster - 2) * vol->sectors_per_cluster;
            if (sectors <= UINT8_MAX) {
                if (block_read(vol->device, lba, sectors,
                               (uint8_t*)buffer + bytes_read) != 0) {
                    kfree(cluster_buf);
                    fat32_release();
                    return -1;
                }
                uint32_t chunk = count * cluster_size;
                bytes_read += chunk;
                to_read -= chunk;
                file->position += chunk;
                file->current_cluster = get_next_cluster(vol, last);
                if (!fat_is_end(vol, file->current_cluster) &&
                    !fat_data_cluster_valid(vol, file->current_cluster)) {
                    kfree(cluster_buf);
                    fat32_release();
                    return -1;
                }
                continue;
            }
        }
        if (read_cluster(vol, file->current_cluster, cluster_buf) != 0) {
            kfree(cluster_buf);
            fat32_release();
            return -1;
        }
        
        uint32_t available = cluster_size - file->cluster_offset;
        uint32_t chunk = (to_read < available) ? (uint32_t)to_read : available;
        if (bytes_read > 0x7FFFFFFFUL - chunk) {
            kfree(cluster_buf);
            fat32_release();
            return -1;
        }
        
        memcpy_s((uint8_t*)buffer + bytes_read, cluster_buf + file->cluster_offset, chunk);
        bytes_read += chunk;
        to_read -= chunk;
        file->position += chunk;
        file->cluster_offset += chunk;
        
        if (file->cluster_offset >= cluster_size) {
            file->current_cluster = get_next_cluster(vol, file->current_cluster);
            if (!file_cluster_valid(vol, file->current_cluster)) {
                kfree(cluster_buf);
                fat32_release();
                return -1;
            }
            file->cluster_offset = 0;
        }
    }
    
    kfree(cluster_buf);
    if (to_read != 0 && bytes_read == 0) {
        fat32_release();
        return -1;
    }
    fat32_release();
    return (int)bytes_read;
}

int fat32_write(fat32_file_t *file, const void *buffer, size_t size) {
    if (!file || !file->in_use || !buffer) return -1;
    if (file->mode != 'w' && file->mode != 'a') return -1;
    if (size > UINT32_MAX - file->position) return -1;
    if (size > 0x7FFFFFFFUL) return -1;
    
    fat32_acquire();
    
    fat32_volume_t *vol = get_volume(file->drive);
    if (!vol) {
        fat32_release();
        return -1;
    }
    if (vol->filesystem_type == FAT32_FORMAT_ISO9660 ||
        (vol->device && (vol->device->flags & BLOCK_FLAG_READ_ONLY))) {
        fat32_release();
        return -1;
    }
    
    size_t bytes_written = 0;
    uint32_t cluster_size;
    if (file_cluster_size(vol, &cluster_size) != 0 ||
        file->cluster_offset >= cluster_size) {
        fat32_release();
        return -1;
    }
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf) {
        fat32_release();
        return -1;
    }
    
    while (size > 0) {
        if (!fat_data_cluster_valid(vol, file->current_cluster)) {
            uint32_t new_cluster = alloc_cluster(vol);
            if (new_cluster == 0) break;
            
            if (file->first_cluster == 0) {
                file->first_cluster = new_cluster;
                file->current_cluster = new_cluster;
            } else {
                uint32_t last = file->first_cluster;
                uint32_t next;
                while (!fat_is_end(vol, next = get_next_cluster(vol, last))) {
                    if (!file_cluster_valid(vol, next)) {
                        free_cluster_chain(vol, new_cluster);
                        kfree(cluster_buf);
                        fat32_release();
                        return -1;
                    }
                    last = next;
                }
                set_next_cluster(vol, last, new_cluster);
                file->current_cluster = new_cluster;
            }
            
            memset_s(cluster_buf, 0, cluster_size);
            if (write_cluster(vol, new_cluster, cluster_buf) != 0) {
                kfree(cluster_buf);
                fat32_release();
                return -1;
            }
        }
        
        if (file->cluster_offset != 0 || size < cluster_size) {
            if (read_cluster(vol, file->current_cluster, cluster_buf) != 0) {
                kfree(cluster_buf);
                fat32_release();
                return -1;
            }
        }
        
        uint32_t available = cluster_size - file->cluster_offset;
        uint32_t chunk = (size < available) ? (uint32_t)size : available;
        if (bytes_written > 0x7FFFFFFFUL - chunk) {
            kfree(cluster_buf);
            fat32_release();
            return -1;
        }
        
        memcpy_s(cluster_buf + file->cluster_offset, (const uint8_t*)buffer + bytes_written, chunk);
        
        if (write_cluster(vol, file->current_cluster, cluster_buf) != 0) {
            kfree(cluster_buf);
            fat32_release();
            return -1;
        }
        
        bytes_written += chunk;
        size -= chunk;
        file->position += chunk;
        file->cluster_offset += chunk;
        
        if (file->cluster_offset >= cluster_size) {
            file->current_cluster = get_next_cluster(vol, file->current_cluster);
            if (!file_cluster_valid(vol, file->current_cluster)) {
                kfree(cluster_buf);
                fat32_release();
                return -1;
            }
            file->cluster_offset = 0;
        }
    }
    
    if (file->position > file->size)
        file->size = file->position;
    
    kfree(cluster_buf);
    fat32_release();
    return (int)bytes_written;
}

int fat32_seek(fat32_file_t *file, uint32_t offset) {
    if (!file || !file->in_use) return -1;
    
    fat32_acquire();
    
    fat32_volume_t *vol = get_volume(file->drive);
    if (!vol) {
        fat32_release();
        return -1;
    }
    if (offset > file->size) {
        fat32_release();
        return -1;
    }
    if (file->is_iso9660) {
        file->position = offset;
        fat32_release();
        return 0;
    }
    
    file->position = offset;
    file->current_cluster = file->first_cluster;
    file->cluster_offset = 0;
    
    uint32_t cluster_size;
    if (file_cluster_size(vol, &cluster_size) != 0) {
        fat32_release();
        return -1;
    }
    while (offset >= cluster_size && !fat_is_end(vol, file->current_cluster)) {
        file->current_cluster = get_next_cluster(vol, file->current_cluster);
        if (!file_cluster_valid(vol, file->current_cluster)) {
            fat32_release();
            return -1;
        }
        offset -= cluster_size;
    }
    
    if (offset >= cluster_size) {
        fat32_release();
        return -1;
    }
    file->cluster_offset = offset;
    fat32_release();
    return 0;
}

uint32_t fat32_tell(fat32_file_t *file) {
    return file ? file->position : 0;
}

int fat32_close(fat32_file_t *file) {
    if (!file || !file->in_use) return -1;
    
    fat32_acquire();
    int result = 0;
    
    if (file->mode == 'w' || file->mode == 'a') {
        fat32_volume_t *vol = get_volume(file->drive);
        result = -1;
        if (vol) {
            int fat_result = sync_fat(vol);
            
            uint8_t drive;
            char rest[FAT32_MAX_PATH];
            if (parse_path(file->path, &drive, rest, sizeof(rest)) == 0 &&
                drive == file->drive) {
                uint32_t dir_cluster;
                char filename[FAT32_MAX_PATH];
                if (navigate_path(vol, rest, &dir_cluster, filename) == 0) {
                    fat32_direntry_t entry;
                    uint32_t cluster, offset;
                    
                    if (find_in_dir(vol, dir_cluster, filename, &entry, &cluster, &offset) == 0) {
                        uint32_t cluster_size;
                        if (file_cluster_size(vol, &cluster_size) == 0 &&
                            cluster_size >= sizeof(fat32_direntry_t) &&
                            offset <= cluster_size - sizeof(fat32_direntry_t)) {
                            uint8_t *cluster_buf = kmalloc(cluster_size);
                            if (cluster_buf) {
                                if (read_cluster(vol, cluster, cluster_buf) == 0) {
                                    fat32_direntry_t *entries = (fat32_direntry_t*)cluster_buf;
                                    uint32_t idx = offset / 32;
                                    entries[idx].file_size = file->size;
                                    entries[idx].first_cluster_high = (uint16_t)(file->first_cluster >> 16);
                                    entries[idx].first_cluster_low = (uint16_t)file->first_cluster;

                                    /* Update modification timestamp */
                                    uint16_t fat_time, fat_date;
                                    get_fat_timestamp(&fat_time, &fat_date);
                                    entries[idx].modified_time = fat_time;
                                    entries[idx].modified_date = fat_date;
                                    entries[idx].accessed_date = fat_date;

                                    if (write_cluster(vol, cluster, cluster_buf) == 0 &&
                                        fat_result == 0) result = 0;
                                }
                                kfree(cluster_buf);
                            }
                        }
                    }
                }
            }
        }
    }
    
    file->in_use = 0;
    fat32_release();
    if (result != 0) printf("Failed to close FAT file\n");
    return result;
}
