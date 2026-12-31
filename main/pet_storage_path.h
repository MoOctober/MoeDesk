#pragma once
#include <stdbool.h>
#include <stddef.h>
#define PET_SD_PATH_MAX 240
#ifndef PET_SD_PREFIX
#define PET_SD_PREFIX "/sdcard"
#endif
#define PET_SD_FULL_MAX (PET_SD_PATH_MAX + sizeof(PET_SD_PREFIX))
/* Slash-delimited, absolute virtual paths. No dot traversal, FAT aliases
 * ending in spaces/dots, backslashes or drive syntax. Raw UTF-8 accepted. */
bool pet_storage_path(const char *virtual_path, char full[PET_SD_FULL_MAX], bool allow_root);
bool pet_storage_decode(const char *encoded, char decoded[PET_SD_PATH_MAX+1]);
