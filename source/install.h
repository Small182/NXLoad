#ifndef NXLOAD_INSTALL_H
#define NXLOAD_INSTALL_H

#include "fichier.h"

typedef enum { INSTALL_UNKNOWN, INSTALL_NSP, INSTALL_XCI } InstallFormat;

InstallFormat install_format(const char *path);
// install_package() result when the card lacks space; the sandbox stub returns
// it too. The pipeline keeps the item queued on it (net_failure.h).
#define INSTALL_ERROR_NO_SPACE "На microSD бракує місця для встановлення. Завантажений пакет збережено."

const char *install_package(FichierJob *job, const char *path, InstallFormat format);

#endif
