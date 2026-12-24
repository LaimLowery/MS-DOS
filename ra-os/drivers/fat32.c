/*
 * Ra OS — Initial FAT32 Read-Only Filesystem Implementation
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Conceptual note:
 *   MS-DOS 4.0 (v4.0/src/DOS/FAT.ASM) pioneered the File Allocation Table
 *   model for PCs. Ra OS preserves FAT compatibility directly with modern
 *   FAT32 microSD cards (the exact partition Raspberry Pi 3B+ boots from).
 */

#include "ra/fat32.h"
#include "ra/sd.h"
#include "ra/string.h"

#define FAT32_EOC 0x0FFFFFF8U

static fat32_volume_t g_vol;
static uint8_t        sector_buf[SD_BLOCK_SIZE];

static inline uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0]        |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16)|
           ((uint32_t)p[3] << 24);
}

static uint32_t cluster_to_lba(uint32_t cluster)
{
    return g_vol.data_lba + (cluster - 2U) * g_vol.sectors_per_cluster;
}

static uint32_t fat32_next_cluster(uint32_t cluster)
{
    uint32_t fat_offset = cluster * 4U;
    uint32_t fat_sector = g_vol.fat_lba + (fat_offset / SD_BLOCK_SIZE);
    uint32_t ent_offset = fat_offset % SD_BLOCK_SIZE;

    uint8_t fat_sec[SD_BLOCK_SIZE];
    if (sd_read_blocks(fat_sector, 1, fat_sec) != RA_OK) {
        return FAT32_EOC;
    }
    return rd32(fat_sec + ent_offset) & 0x0FFFFFFFU;
}

static bool is_valid_fat32_bpb(const uint8_t *bpb)
{
    if (rd16(bpb + 510) != 0xAA55U) {
        return false;
    }
    uint16_t bps = rd16(bpb + 11);
    uint8_t  spc = bpb[13];
    uint16_t rsv = rd16(bpb + 14);
    uint8_t  nfats = bpb[16];
    uint16_t root_cnt = rd16(bpb + 17);
    uint16_t fat16_sz = rd16(bpb + 22);
    uint32_t fat32_sz = rd32(bpb + 36);

    return (bps == 512U && spc > 0 && rsv > 0 && nfats > 0 &&
            root_cnt == 0 && fat16_sz == 0 && fat32_sz > 0);
}

int fat32_mount(void)
{
    memset(&g_vol, 0, sizeof(g_vol));

    if (!sd_get_info()->initialized) {
        return RA_ERR_IO;
    }

    /* Read LBA 0 (either MBR or superfloppy FAT32 VBR) */
    if (sd_read_blocks(0, 1, sector_buf) != RA_OK) {
        return RA_ERR_IO;
    }

    uint32_t part_lba = 0;
    if (!is_valid_fat32_bpb(sector_buf)) {
        /* Parse standard 4-entry MBR partition table at offset 446 */
        if (rd16(sector_buf + 510) != 0xAA55U) {
            return RA_ERR_INVALID;
        }
        bool found = false;
        for (int i = 0; i < 4; i++) {
            const uint8_t *pe = sector_buf + 446 + i * 16;
            uint8_t ptype = pe[4];
            if (ptype == 0x0BU || ptype == 0x0CU) { /* FAT32 CHS or LBA */
                part_lba = rd32(pe + 8);
                found = true;
                break;
            }
        }
        if (!found || part_lba == 0) {
            return RA_ERR_NOTFOUND;
        }
        if (sd_read_blocks(part_lba, 1, sector_buf) != RA_OK) {
            return RA_ERR_IO;
        }
        if (!is_valid_fat32_bpb(sector_buf)) {
            return RA_ERR_INVALID;
        }
    }

    uint16_t reserved = rd16(sector_buf + 14);
    uint8_t  num_fats = sector_buf[16];
    uint32_t fat_sz   = rd32(sector_buf + 36);

    g_vol.part_lba            = part_lba;
    g_vol.sectors_per_cluster = sector_buf[13];
    g_vol.fat_lba             = part_lba + reserved;
    g_vol.data_lba            = g_vol.fat_lba + (uint32_t)num_fats * fat_sz;
    g_vol.root_cluster        = rd32(sector_buf + 44);

    memcpy(g_vol.volume_label, sector_buf + 71, 11);
    g_vol.volume_label[11] = '\0';
    for (int i = 10; i >= 0 && g_vol.volume_label[i] == ' '; i--) {
        g_vol.volume_label[i] = '\0';
    }
    if (g_vol.volume_label[0] == '\0') {
        strncpy(g_vol.volume_label, "NO NAME", sizeof(g_vol.volume_label) - 1);
    }

    g_vol.mounted = true;
    return RA_OK;
}

bool fat32_is_mounted(void)
{
    return g_vol.mounted;
}

const fat32_volume_t *fat32_get_volume(void)
{
    return &g_vol;
}

static void decode_83_name(const uint8_t raw[11], char out[13])
{
    int pos = 0;
    int name_end = 7;
    while (name_end >= 0 && raw[name_end] == ' ') {
        name_end--;
    }
    for (int i = 0; i <= name_end; i++) {
        out[pos++] = (char)raw[i];
    }

    int ext_end = 10;
    while (ext_end >= 8 && raw[ext_end] == ' ') {
        ext_end--;
    }
    if (ext_end >= 8) {
        out[pos++] = '.';
        for (int i = 8; i <= ext_end; i++) {
            out[pos++] = (char)raw[i];
        }
    }
    out[pos] = '\0';
}

int32_t fat32_list_root(fat32_dirent_t *out, uint32_t max_entries)
{
    if (!g_vol.mounted || !out || max_entries == 0) {
        return RA_ERR_INVALID;
    }

    uint32_t count = 0;
    uint32_t cluster = g_vol.root_cluster;

    while (cluster >= 2 && cluster < FAT32_EOC && count < max_entries) {
        uint32_t lba = cluster_to_lba(cluster);
        for (uint32_t s = 0; s < g_vol.sectors_per_cluster && count < max_entries; s++) {
            if (sd_read_blocks(lba + s, 1, sector_buf) != RA_OK) {
                return (int32_t)count;
            }
            for (uint32_t off = 0; off < SD_BLOCK_SIZE; off += 32) {
                const uint8_t *e = sector_buf + off;
                if (e[0] == 0x00) {
                    return (int32_t)count; /* End of directory */
                }
                if (e[0] == 0xE5) {
                    continue; /* Deleted entry */
                }
                uint8_t attr = e[11];
                if (attr == 0x0F || (attr & 0x08)) {
                    continue; /* Skip LFN entries and volume labels */
                }

                decode_83_name(e, out[count].name);
                out[count].is_dir = (attr & 0x10) != 0;
                out[count].first_cluster =
                    ((uint32_t)rd16(e + 20) << 16) | (uint32_t)rd16(e + 26);
                out[count].size = rd32(e + 28);
                count++;
                if (count >= max_entries) {
                    return (int32_t)count;
                }
            }
        }
        cluster = fat32_next_cluster(cluster);
    }

    return (int32_t)count;
}

int fat32_open(const char *filename, fat32_file_t *out)
{
    if (!g_vol.mounted || !filename || !out) {
        return RA_ERR_INVALID;
    }

    fat32_dirent_t entries[64];
    int32_t n = fat32_list_root(entries, RA_ARRAY_LEN(entries));
    if (n < 0) {
        return RA_ERR_IO;
    }

    for (int32_t i = 0; i < n; i++) {
        if (!entries[i].is_dir && ra_strcasecmp(entries[i].name, filename) == 0) {
            strncpy(out->name, entries[i].name, sizeof(out->name) - 1);
            out->name[sizeof(out->name) - 1] = '\0';
            out->size          = entries[i].size;
            out->first_cluster = entries[i].first_cluster;
            out->is_dir        = false;
            return RA_OK;
        }
    }
    return RA_ERR_NOTFOUND;
}

int32_t fat32_read(const fat32_file_t *file, uint32_t offset, void *buf, uint32_t len)
{
    if (!g_vol.mounted || !file || !buf) {
        return RA_ERR_INVALID;
    }
    if (offset >= file->size || len == 0) {
        return 0;
    }
    if (offset + len > file->size) {
        len = file->size - offset;
    }

    uint32_t cluster_bytes = g_vol.sectors_per_cluster * SD_BLOCK_SIZE;
    uint32_t cluster = file->first_cluster;

    /* Skip leading clusters to reach `offset` */
    uint32_t skip_clusters = offset / cluster_bytes;
    uint32_t cur_in_cluster = offset % cluster_bytes;
    while (skip_clusters-- > 0 && cluster >= 2 && cluster < FAT32_EOC) {
        cluster = fat32_next_cluster(cluster);
    }

    uint8_t *dst = (uint8_t *)buf;
    uint32_t total_read = 0;

    while (total_read < len && cluster >= 2 && cluster < FAT32_EOC) {
        uint32_t lba = cluster_to_lba(cluster);
        uint32_t sec_idx = cur_in_cluster / SD_BLOCK_SIZE;
        uint32_t sec_off = cur_in_cluster % SD_BLOCK_SIZE;

        while (sec_idx < g_vol.sectors_per_cluster && total_read < len) {
            if (sd_read_blocks(lba + sec_idx, 1, sector_buf) != RA_OK) {
                return (total_read > 0) ? (int32_t)total_read : RA_ERR_IO;
            }
            uint32_t avail = SD_BLOCK_SIZE - sec_off;
            uint32_t chunk = RA_MIN(avail, len - total_read);
            memcpy(dst + total_read, sector_buf + sec_off, chunk);
            total_read += chunk;
            sec_idx++;
            sec_off = 0;
        }

        cur_in_cluster = 0;
        if (total_read < len) {
            cluster = fat32_next_cluster(cluster);
        }
    }

    return (int32_t)total_read;
}
