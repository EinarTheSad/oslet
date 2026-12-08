#include "private.h"

#define ISO9660_SECTOR_SIZE 2048
#define ISO9660_DIRECTORY 0x02

typedef struct {
    uint32_t sector;
    uint32_t size;
    uint8_t flags;
    char name[FAT32_MAX_PATH];
} iso_record_t;

static uint32_t iso_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int iso_record_name(const uint8_t *record, uint8_t length,
                           char *name, size_t capacity) {
    uint8_t name_length;
    size_t output = 0;
    if (!record || !name || capacity == 0 || length < 34)
        return -1;
    name_length = record[32];
    if ((uint16_t)33 + name_length > length)
        return -1;
    if (name_length == 1 && (record[33] == 0 || record[33] == 1))
        return 1;

    for (uint8_t i = 0; i < name_length; i++) {
        uint8_t ch = record[33 + i];
        if (ch == ';')
            break;
        if (output + 1 >= capacity)
            return -1;
        name[output++] = (char)ch;
    }
    while (output && name[output - 1] == '.')
        output--;
    name[output] = '\0';
    return output ? 0 : 1;
}

static int iso_find_child(fat32_volume_t *vol, uint32_t dir_sector,
                          uint32_t dir_size, const char *name,
                          iso_record_t *found) {
    if (!dir_size)
        return FAT32_NOT_FOUND;
    uint8_t *sector = kmalloc(ISO9660_SECTOR_SIZE);
    if (!sector)
        return -1;
    uint32_t sectors = (dir_size - 1) / ISO9660_SECTOR_SIZE + 1;
    for (uint32_t i = 0; i < sectors; i++) {
        if (block_read(vol->device, (uint64_t)dir_sector + i, 1, sector) != 0) {
            kfree(sector);
            return -1;
        }
        uint32_t valid = dir_size - i * ISO9660_SECTOR_SIZE;
        if (valid > ISO9660_SECTOR_SIZE)
            valid = ISO9660_SECTOR_SIZE;
        for (uint32_t offset = 0; offset < valid; ) {
            uint8_t length = sector[offset];
            if (!length)
                break;
            if (length < 34 || offset + length > valid) {
                kfree(sector);
                return -1;
            }
            char child_name[FAT32_MAX_PATH];
            int name_result = iso_record_name(sector + offset, length,
                                              child_name, sizeof(child_name));
            if (name_result < 0) {
                kfree(sector);
                return -1;
            }
            if (name_result == 0 && strcasecmp_s(child_name, name) == 0) {
                found->sector = iso_le32(sector + offset + 2);
                found->size = iso_le32(sector + offset + 10);
                found->flags = sector[offset + 25];
                strcpy_s(found->name, child_name, sizeof(found->name));
                kfree(sector);
                return 0;
            }
            offset += length;
        }
    }
    kfree(sector);
    return FAT32_NOT_FOUND;
}

static int iso_resolve(fat32_volume_t *vol, const char *path,
                       iso_record_t *record) {
    if (!vol || !path || !record ||
        vol->filesystem_type != FAT32_FORMAT_ISO9660)
        return -1;
    iso_record_t current = {
        .sector = vol->root_sector,
        .size = vol->root_size,
        .flags = ISO9660_DIRECTORY
    };
    char copy[FAT32_MAX_PATH];
    if (strlen_s(path) >= sizeof(copy))
        return -1;
    strcpy_s(copy, path, sizeof(copy));
    char *part = copy;
    while (*part == '/')
        part++;
    while (*part) {
        char *end = part;
        while (*end && *end != '/')
            end++;
        char saved = *end;
        *end = '\0';
        if (*part && strcmp_s(part, ".") != 0) {
            if (!(current.flags & ISO9660_DIRECTORY))
                return -1;
            iso_record_t child;
            int result = iso_find_child(vol, current.sector, current.size,
                                        part, &child);
            if (result != 0)
                return result;
            current = child;
        }
        if (!saved)
            break;
        part = end + 1;
        while (*part == '/')
            part++;
    }
    *record = current;
    return 0;
}

int iso9660_mount(uint8_t drive_letter, block_device_t *device) {
    uint8_t *sector;
    fat32_volume_t *vol = NULL;
    if (!device || device->sector_size != ISO9660_SECTOR_SIZE ||
        device->sector_count <= 16)
        return -1;
    sector = kmalloc(ISO9660_SECTOR_SIZE);
    if (!sector)
        return -1;
    if (block_read(device, 16, 1, sector) != 0 ||
        sector[0] != 1 || memcmp_s(sector + 1, "CD001", 5) != 0 ||
        sector[6] != 1 || sector[156] < 34 ||
        !(sector[156 + 25] & ISO9660_DIRECTORY) ||
        sector[128] != (ISO9660_SECTOR_SIZE & 0xFF) ||
        sector[129] != (ISO9660_SECTOR_SIZE >> 8)) {
        kfree(sector);
        return -1;
    }

    uint32_t root_sector = iso_le32(sector + 156 + 2);
    uint32_t root_size = iso_le32(sector + 156 + 10);
    kfree(sector);
    if (!root_size || root_sector >= device->sector_count ||
        ((uint64_t)root_sector +
         (root_size - 1) / ISO9660_SECTOR_SIZE + 1) >
            device->sector_count)
        return -1;

    fat32_acquire();
    for (int i = 0; i < FAT32_MAX_VOLUMES; i++) {
        if (!volumes[i].mounted) {
            vol = &volumes[i];
            break;
        }
    }
    if (!vol) {
        fat32_release();
        return -1;
    }
    memset_s(vol, 0, sizeof(*vol));
    vol->drive_letter = toupper_s(drive_letter);
    vol->mounted = 1;
    vol->filesystem_type = FAT32_FORMAT_ISO9660;
    vol->device = device;
    vol->bytes_per_sector = ISO9660_SECTOR_SIZE;
    vol->root_sector = root_sector;
    vol->root_size = root_size;
    fat32_release();
    return 0;
}

int iso9660_lookup(fat32_volume_t *vol, const char *path,
                   fat32_dirent_t *entry) {
    iso_record_t record;
    if (!entry || iso_resolve(vol, path, &record) != 0)
        return -1;
    memset_s(entry, 0, sizeof(*entry));
    strcpy_s(entry->name, record.name[0] ? record.name : "/",
             sizeof(entry->name));
    entry->size = record.size;
    entry->first_cluster = record.sector;
    entry->is_directory = (record.flags & ISO9660_DIRECTORY) != 0;
    entry->attr = entry->is_directory ? FAT_ATTR_DIRECTORY :
                                       FAT_ATTR_READ_ONLY;
    return 0;
}

int iso9660_list_dir(fat32_volume_t *vol, const char *path,
                     fat32_dirent_t *entries, int max_entries,
                     uint32_t offset) {
    iso_record_t directory;
    uint8_t *sector;
    if (!entries || max_entries <= 0 ||
        iso_resolve(vol, path, &directory) != 0 ||
        !(directory.flags & ISO9660_DIRECTORY) || !directory.size)
        return -1;
    sector = kmalloc(ISO9660_SECTOR_SIZE);
    if (!sector)
        return -1;
    uint32_t sectors = (directory.size - 1) / ISO9660_SECTOR_SIZE + 1;
    int count = 0;
    for (uint32_t i = 0; i < sectors && count < max_entries; i++) {
        if (block_read(vol->device, (uint64_t)directory.sector + i, 1,
                       sector) != 0) {
            kfree(sector);
            return -1;
        }
        uint32_t valid = directory.size - i * ISO9660_SECTOR_SIZE;
        if (valid > ISO9660_SECTOR_SIZE)
            valid = ISO9660_SECTOR_SIZE;
        for (uint32_t pos = 0; pos < valid && count < max_entries; ) {
            uint8_t length = sector[pos];
            if (!length)
                break;
            if (length < 34 || pos + length > valid) {
                kfree(sector);
                return -1;
            }
            char name[FAT32_MAX_PATH];
            int parsed = iso_record_name(sector + pos, length, name,
                                         sizeof(name));
            if (parsed < 0) {
                kfree(sector);
                return -1;
            }
            if (parsed == 0) {
                if (offset) {
                    offset--;
                } else {
                    memset_s(&entries[count], 0, sizeof(entries[count]));
                    strcpy_s(entries[count].name, name,
                             sizeof(entries[count].name));
                    entries[count].size = iso_le32(sector + pos + 10);
                    entries[count].first_cluster = iso_le32(sector + pos + 2);
                    entries[count].is_directory =
                        (sector[pos + 25] & ISO9660_DIRECTORY) != 0;
                    entries[count].attr = entries[count].is_directory ?
                        FAT_ATTR_DIRECTORY : FAT_ATTR_READ_ONLY;
                    count++;
                }
            }
            pos += length;
        }
    }
    kfree(sector);
    return count;
}

fat32_file_t *iso9660_open(fat32_volume_t *vol, const char *path) {
    fat32_dirent_t entry;
    fat32_file_t *file = NULL;
    if (iso9660_lookup(vol, path, &entry) != 0 || entry.is_directory)
        return NULL;
    for (int i = 0; i < FAT32_MAX_OPEN_FILES; i++) {
        if (!open_files[i].in_use) {
            file = &open_files[i];
            break;
        }
    }
    if (!file)
        return NULL;
    memset_s(file, 0, sizeof(*file));
    file->position = 0;
    file->size = entry.size;
    file->first_cluster = entry.first_cluster;
    file->current_cluster = entry.first_cluster;
    file->drive = vol->drive_letter;
    file->mode = 'r';
    file->is_iso9660 = 1;
    file->in_use = 1;
    return file;
}

int iso9660_read(fat32_file_t *file, void *buffer, size_t size) {
    fat32_volume_t *vol;
    uint8_t *sector;
    size_t bytes_read = 0;
    if (!file || !file->in_use || !file->is_iso9660 || !buffer)
        return -1;
    vol = get_volume(file->drive);
    if (!vol || vol->filesystem_type != FAT32_FORMAT_ISO9660)
        return -1;
    if (file->position >= file->size)
        return 0;
    if (size > file->size - file->position)
        size = file->size - file->position;
    if (size > 0x7FFFFFFFUL)
        return -1;
    sector = kmalloc(ISO9660_SECTOR_SIZE);
    if (!sector)
        return -1;
    while (bytes_read < size) {
        uint32_t sector_offset = file->position % ISO9660_SECTOR_SIZE;
        uint64_t lba = (uint64_t)file->first_cluster +
                       file->position / ISO9660_SECTOR_SIZE;
        if (block_read(vol->device, lba, 1, sector) != 0) {
            kfree(sector);
            return -1;
        }
        size_t chunk = ISO9660_SECTOR_SIZE - sector_offset;
        if (chunk > size - bytes_read)
            chunk = size - bytes_read;
        memcpy_s((uint8_t *)buffer + bytes_read, sector + sector_offset, chunk);
        file->position += (uint32_t)chunk;
        bytes_read += chunk;
    }
    kfree(sector);
    return (int)bytes_read;
}
