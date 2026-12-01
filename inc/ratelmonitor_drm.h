#ifndef RATELMONITOR_DRM_H
#define RATELMONITOR_DRM_H

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include "ratelmonitor_utils.h"
#include "ratelmonitor_gpu_sysfs.h"

typedef struct {
    uint32_t domain;
    uint32_t bus;
    uint32_t device;
    uint32_t function;
} ratelmonitor_dbdf_t;

ratelmonitor_status_t ratelmonitor_parse_dbdf_from_sysfs(const char *sysfs_path, ratelmonitor_dbdf_t *dbdf);

uint32_t ratelmonitor_get_location_id_from_dbdf(const ratelmonitor_dbdf_t *dbdf);

bool ratelmonitor_is_card_name(const char *name);

bool ratelmonitor_is_amd_gpu(const char *device_path);

ratelmonitor_status_t ratelmonitor_get_canonical_device_path(char **canonical, char device_path[PATH_MAX]);

ratelmonitor_status_t ratelmonitor_get_device_path(const char *card_name, char device_path[PATH_MAX]);

ratelmonitor_status_t ratelmonitor_open_power_usage(ratelmonitor_gpu_sysfs_t* gpu_sysfs, const char *sysfs_path);

ratelmonitor_status_t ratelmonitor_read_power_cap(const char *device_path, uint64_t *power_cap);

ratelmonitor_status_t ratelmonitor_read_vram_total(const char *device_path, uint64_t *vram_total);

#endif // RATELMONITOR_DRM_H