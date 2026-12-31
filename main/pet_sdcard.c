
#include "pet_sdcard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "diskio_sdmmc.h"
#include "ff.h"

#define SD_MOUNT_POINT "/sdcard"
#define SD_DRIVE       "0:"

static const char *TAG = "pet_sdcard";
static sdmmc_card_t *s_card = NULL;
static FATFS *s_fs = NULL;
static bool s_available = false;

esp_err_t pet_sdcard_init(void)
{
    /* --- 1. init host + slot, in the official mount order --- */
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    sdmmc_slot_config_t slot_config = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_config.width = 1;
    slot_config.clk  = GPIO_NUM_38;
    slot_config.cmd  = GPIO_NUM_21;
    slot_config.d0   = GPIO_NUM_39;

    esp_err_t err = host.init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "host init failed: %s", esp_err_to_name(err));
        return err;
    }
    err = sdmmc_host_init_slot(host.slot, &slot_config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "slot init failed: %s", esp_err_to_name(err));
        return err;
    }

    /* --- 2. init card, print physical info --- */
    s_card = (sdmmc_card_t *)calloc(1, sizeof(sdmmc_card_t));
    if (s_card == NULL) {
        return ESP_ERR_NO_MEM;
    }
    err = sdmmc_card_init(&host, s_card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no SD card on bus (CLK38/CMD21/D0): %s", esp_err_to_name(err));
        free(s_card);
        s_card = NULL;
        return err;
    }

    ESP_LOGI(TAG, "SD card detected:");
    sdmmc_card_print_info(stdout, s_card);

    /* --- 3. register diskio for pdrv 0, register VFS --- */
    const BYTE pdrv = 0;
    ff_diskio_register_sdmmc(pdrv, s_card);

    esp_vfs_fat_conf_t vfs_conf = {
        .base_path = SD_MOUNT_POINT,
        .fat_drive = SD_DRIVE,
        .max_files = 5,
    };
    err = esp_vfs_fat_register_cfg(&vfs_conf, &s_fs);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "vfs register failed: %s", esp_err_to_name(err));
        return err;
    }

    FRESULT fres = f_mount(s_fs, SD_DRIVE, 1);
    if (fres != FR_OK) {
        ESP_LOGW(TAG, "f_mount failed (%d)", fres);
        return ESP_FAIL;
    }

    s_available = true;
    ESP_LOGI(TAG, "SD card mounted at %s", SD_MOUNT_POINT);

    DIR *d = opendir(SD_MOUNT_POINT);
    if (d == NULL) {
        ESP_LOGW(TAG, "opendir failed");
        return ESP_OK;
    }
    int shown = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && shown < 20) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        ESP_LOGI(TAG, "  /%s", ent->d_name);
        shown++;
    }
    closedir(d);
    if (shown == 0) {
        ESP_LOGI(TAG, "  (root directory empty)");
    }
    return ESP_OK;
}

bool pet_sdcard_available(void)
{
    return s_available;
}

bool pet_sdcard_space(uint64_t *total, uint64_t *free_bytes)
{
    if (!s_available || !s_card || !total || !free_bytes) return false;
    DWORD free_clusters = 0;
    FATFS *fs = NULL;
    if (f_getfree(SD_DRIVE, &free_clusters, &fs) != FR_OK || !fs ||
        fs->n_fatent < 2 || free_clusters > fs->n_fatent - 2) return false;
    uint64_t cluster_bytes = (uint64_t)fs->csize * s_card->csd.sector_size;
    *total = (uint64_t)(fs->n_fatent - 2) * cluster_bytes;
    *free_bytes = (uint64_t)free_clusters * cluster_bytes;
    return true;
}
