#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <limits.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>

#include "ratelmonitor_utils.h"
#include "ratelmonitor_drm.h"
#include "ratelmonitor_gpu_metrics.h"

ratelmonitor_status_t ratelmonitor_parse_dbdf_from_sysfs(const char *sysfs_path, ratelmonitor_dbdf_t *dbdf)
{
    if (sysfs_path == NULL || dbdf == NULL)
        return RATELMONITOR_STATUS_INVALID_PTR;
    const char *last_slash = strrchr(sysfs_path, '/');
    const char *component = last_slash == NULL ? sysfs_path : last_slash + 1;

    char trailing;
    if (sscanf(component, "%4x:%2x:%2x.%1x%c", 
        &dbdf->domain, &dbdf->bus, &dbdf->device, &dbdf->function, &trailing) != 4 ||
        dbdf->domain > 0xffffU || dbdf->bus > 0xffU || dbdf->device > 0x1fU || dbdf->function > 7U) 
    {
        return RATELMONITOR_STATUS_PARSE_FAILED;
    }
    return RATELMONITOR_STATUS_SUCCESS;
}


uint32_t ratelmonitor_get_location_id_from_dbdf(const ratelmonitor_dbdf_t *dbdf)
{
    return (uint32_t)((dbdf->bus << 8) | (dbdf->device << 3) | dbdf->function);
}


bool ratelmonitor_is_card_name(const char *name)
{
    if (strncmp(name, "card", 4) != 0 || name[4] == '\0')
        return false;

    const unsigned char *cursor = (const unsigned char *)name + 4;
    for (; *cursor != '\0'; cursor++) {
        if (!isdigit(*cursor)) return false;
    }
    return true;
}


bool ratelmonitor_is_amd_gpu(const char *device_path)
{
    if (device_path == NULL) return false;

    uint8_t vendor[4096] = {0};
    size_t readed;

    if (ratelmonitor_gpu_sysfs_orc(device_path, "vendor", vendor, &readed) != RATELMONITOR_STATUS_SUCCESS)
        return false;

    return memcmp(vendor, AMD_VENDOR_ID, strlen(AMD_VENDOR_ID)) == 0;
}


ratelmonitor_status_t ratelmonitor_get_device_path(const char *card_name, char device_path[PATH_MAX])
{
    if (card_name == NULL) return RATELMONITOR_STATUS_INVALID_PTR;

    char card_path[PATH_MAX];

    MAKE_PATH(card_path, PATH_MAX, DRM_CLASS_PATH, card_name, "%s");
    MAKE_PATH(device_path, PATH_MAX, card_path, "device", "%s");

    return RATELMONITOR_STATUS_SUCCESS;
}


ratelmonitor_status_t ratelmonitor_get_canonical_device_path(char **canonical, char device_path[PATH_MAX])
{
    if (canonical == NULL || device_path == NULL)
        return RATELMONITOR_STATUS_INVALID_PTR;
    *canonical = realpath(device_path, NULL);
    if (*canonical == NULL) return RATELMONITOR_STATUS_OUT_OF_MEMORY;
    return RATELMONITOR_STATUS_SUCCESS;
}


/* 
 * HWMON
 */

static ratelmonitor_status_t cb(const char *name, void *arg)
{
    char *hwmon_dir = (char *)arg;

    if (name == NULL || hwmon_dir == NULL)
        return RATELMONITOR_STATUS_INVALID_PTR;

    snprintf(hwmon_dir, PATH_MAX, "%s", name);

    return RATELMONITOR_STATUS_STOP;
}

static ratelmonitor_status_t ratelmonitor_get_hwmon_path(const char *device_path, char hwmon_path[PATH_MAX])
{
    if (device_path == NULL || hwmon_path == NULL)
        return RATELMONITOR_STATUS_INVALID_PTR;

    char full_hwmon_path[PATH_MAX] = {0};
    MAKE_PATH(full_hwmon_path, PATH_MAX, device_path, "hwmon", "%s");

    char hwmon_dir[PATH_MAX] = {0};

    ratelmonitor_status_t status = for_each_entry_in_dir(full_hwmon_path, DT_DIR, cb, hwmon_dir);

    if (status == RATELMONITOR_STATUS_SUCCESS) {
        MAKE_PATH(hwmon_path, PATH_MAX, full_hwmon_path, hwmon_dir, "%s");
        return RATELMONITOR_STATUS_SUCCESS;
    }

    return RATELMONITOR_STATUS_NOT_FOUND;
}



static ratelmonitor_status_t ratelmonitor_find_path(const char *path, const char potential_paths[][32], size_t num_paths, char* found_path)
{
    if (path == NULL || potential_paths == NULL || found_path == NULL)
        return RATELMONITOR_STATUS_INVALID_PTR;

    char tmp[PATH_MAX] = {0};


    bool found = false;
    for (size_t i = 0; i < num_paths; i++) {
        MAKE_PATH(tmp, PATH_MAX, path, potential_paths[i], "%s");
        if (access(tmp, R_OK) == 0) {
            found = true;
            break;
        }
    }

    if (!found) {
        return RATELMONITOR_STATUS_NOT_FOUND;
    }

    snprintf(found_path, PATH_MAX, "%s", tmp);

    return RATELMONITOR_STATUS_SUCCESS;
}


/* 
 * Power Usage
 */
ratelmonitor_status_t ratelmonitor_open_power_usage(ratelmonitor_gpu_sysfs_t* gpu_sysfs, const char *sysfs_path)
{
    if (gpu_sysfs == NULL || sysfs_path == NULL)
        return RATELMONITOR_STATUS_INVALID_PTR;

    char hwmon_path[PATH_MAX];
    RATELMONITOR_TRY(ratelmonitor_get_hwmon_path(sysfs_path, hwmon_path));

    const char potential_paths[][32] = {
        "power1_average",
        "power1_input"
    };
    size_t num_paths = sizeof(potential_paths) / sizeof(potential_paths[0]);

    char power_path[PATH_MAX];
    RATELMONITOR_TRY(ratelmonitor_find_path(hwmon_path, potential_paths, num_paths, power_path));

    RATELMONITOR_TRY(ratelmonitor_open_gpu_sysfs_2(gpu_sysfs, power_path));

    return RATELMONITOR_STATUS_SUCCESS;
}


/* 
 * Power Cap
 */
ratelmonitor_status_t ratelmonitor_read_power_cap(const char *device_path, uint64_t *power_cap)
{
    if (device_path == NULL || power_cap == NULL)
        return RATELMONITOR_STATUS_INVALID_PTR;

    char hwmon_path[PATH_MAX];
    if (ratelmonitor_get_hwmon_path(device_path, hwmon_path) != RATELMONITOR_STATUS_SUCCESS) {
        return RATELMONITOR_STATUS_NOT_FOUND;
    }

    const char potential_paths[][32] = {
        "power1_cap"
    };
    size_t num_paths = sizeof(potential_paths) / sizeof(potential_paths[0]);

    char power_cap_path[PATH_MAX];
    if (ratelmonitor_find_path(hwmon_path, potential_paths, num_paths, power_cap_path) != RATELMONITOR_STATUS_SUCCESS) {
        return RATELMONITOR_STATUS_NOT_FOUND;
    }

    uint8_t buffer[4096] = {0};
    size_t bytes_read = 0;

    int fd = open(power_cap_path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return RATELMONITOR_STATUS_OPEN_FAILED;

    bytes_read = read(fd, buffer, sizeof(buffer) - 1);
    close(fd);

    *power_cap = -1;
    if (bytes_read != 0) {
        *power_cap =  strtoll((const char*)buffer, NULL, 10) / 1000000; // convert from uW to W
    }

    return RATELMONITOR_STATUS_SUCCESS;
}


/*
 * VRAM Total
 */
ratelmonitor_status_t ratelmonitor_read_vram_total(const char *device_path, uint64_t *vram_total)
{
    if (device_path == NULL || vram_total == NULL)
        return RATELMONITOR_STATUS_INVALID_PTR;

    uint8_t buffer[4096] = {0};
    size_t bytes_read = 0;

    ratelmonitor_status_t status = ratelmonitor_gpu_sysfs_orc(device_path, "mem_info_vram_total", buffer, &bytes_read);
    if (status != RATELMONITOR_STATUS_SUCCESS) {
        return status;
    }

    *vram_total = -1;
    if (bytes_read != 0) {
        *vram_total = strtoll((const char*)buffer, NULL, 10);
    }

    return RATELMONITOR_STATUS_SUCCESS;
}