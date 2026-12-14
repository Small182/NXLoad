#ifndef NXLOAD_INSTALL_H
#define NXLOAD_INSTALL_H

#include "fichier.h"

typedef enum { INSTALL_UNKNOWN, INSTALL_NSP, INSTALL_XCI } InstallFormat;

InstallFormat install_format(const char *path);
// install_package() result when the card lacks space; the sandbox stub returns
// it too. The pipeline keeps the item queued on it (net_failure.h).
#define INSTALL_ERROR_NO_SPACE "На microSD бракує місця для встановлення. Завантажений пакет збережено."

// INST-1: FichierJob.install_part while a package of several parts installs:
// the part (from 1) and the parts to install, the content meta type (0x80
// game, 0x81 update, 0x82 DLC) and its version; 0 otherwise.
static inline uint64_t install_part_pack(unsigned part, unsigned parts, unsigned type, uint32_t version) {
    return (uint64_t)version | (uint64_t)(type & 0xff) << 32 | (uint64_t)(part & 0xff) << 40 |
           (uint64_t)(parts & 0xff) << 48;
}
#define INSTALL_PART_VERSION(packed) ((uint32_t)(packed))
#define INSTALL_PART_TYPE(packed) ((unsigned)((packed) >> 32 & 0xff))
#define INSTALL_PART_NUMBER(packed) ((unsigned)((packed) >> 40 & 0xff))
#define INSTALL_PART_COUNT(packed) ((unsigned)((packed) >> 48 & 0xff))

// NULL on success. A package of several parts (base game, update, DLC)
// installs them one by one; on success it leaves a summary in job->message
// and sets job->install_summary.
const char *install_package(FichierJob *job, const char *path, InstallFormat format);

#endif
