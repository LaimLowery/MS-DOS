/*
 * Ra OS — Initial FAT32 Read-Only Filesystem Driver (microSD)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_FAT32_H
#define RA_FAT32_H

#include "ra/types.h"

typedef struct {
    char     name[13];     /* Formatted 8.3 name, e.g. "KERNEL8.IMG" */
    uint32_t size;         /* File size in bytes */
    uint32_t first_cluster;
    bool     is_dir;
} fat32_dirent_t;

typedef struct {
    char     name[13];
    uint32_t size;
    uint32_t first_cluster;
    bool     is_dir;
} fat32_file_t;

typedef struct {
    bool     mounted;
    uint32_t part_lba;
    uint32_t fat_lba;
    uint32_t data_lba;
    uint32_t sectors_per_cluster;
    uint32_t root_cluster;
    char     volume_label[12];
} fat32_volume_t;

/* Probe MBR/BPB on microSD and mount the first FAT32 partition */
int  fat32_mount(void);
bool fat32_is_mounted(void);
const fat32_volume_t *fat32_get_volume(void);

/* List files in the root directory; returns number of entries populated */
int32_t fat32_list_root(fat32_dirent_t *out, uint32_t max_entries);

/* Open a file in the root directory by 8.3 name (case-insensitive) */
int fat32_open(const char *filename, fat32_file_t *out);

/* Read up to `len` bytes from `file` starting at `offset`; returns bytes read */
int32_t fat32_read(const fat32_file_t *file, uint32_t offset, void *buf, uint32_t len);

#endif /* RA_FAT32_H */
