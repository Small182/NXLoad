#include "pipeline.h"

#include <unistd.h>

#include "install.h"
#include "port_ledger.h"
#include "unpack.h"
#include "platform/log.h"

void download_worker(void *arg) {
    FichierJob *job = arg;
    const char *path = job->url;
    if (job->app_update) {
        const char *error = stage_update(job, path, &app.active_transfer.update);
        job->update_staged = error == NULL;
        job->result = error ? error : "Очікуйте встановлення";
        return;
    }
    if (!job->local_unpack && !job->local_install) {
        fichier_download(job);
        if (atomic_load(&job->cancelled) || !fichier_job_saved(job)) return;
        if (job->homebrew_port && !job->install_after_download) {
            // Kept for a later unpack from Saved; without it that unpack has no owner.
            if (job->port_owner && job->port_owner[0] && !port_owner_write_sidecar(job->path, job->port_owner))
                log_error("port owner not saved next to the archive");
            return;
        }
        path = job->path;
    }
    // Archive and installation I/O share the console with the active game card.
    svcSetThreadPriority(threadGetCurHandle(), STORAGE_WORKER_PRIORITY);
    fsSetPriority(FsPriority_Low);
    bool archive_delete_failed = false, nsp_delete_failed = false, port_files_copied = false, xci_saved = false;
    bool port_files_kept = false;
    if (job->local_unpack || archive_name(path) || archive_signature(path)) {
        UnpackedPackages packages = {0};
        const char *error = unpack_archive(job, path, NXLOAD_DOWNLOAD_DIR, &packages);
        if (error) {
            job->result = error;
            return;
        }
        if (!job->install_after_download) {
            bool delete_archive = job->delete_rar && !packages.has_port_files;
            archive_delete_failed = delete_archive && unlink(path) != 0;
            if (delete_archive && !archive_delete_failed) port_owner_remove_sidecar(path);
            job->result = archive_delete_failed ? "Розпаковано · не вдалося видалити архів" :
                          delete_archive ? "Архів розпаковано й видалено" : "Архів розпаковано й збережено";
            return;
        }
        InstallFormat formats[ARCHIVE_PACKAGE_LIMIT];
        for (size_t i = 0; i < packages.count; ++i) {
            formats[i] = install_format(packages.paths[i]);
            if (formats[i] == INSTALL_UNKNOWN) {
                job->result = "Архів розпаковано. Для NSZ і XCZ використовуй DBI.";
                return;
            }
        }
        for (size_t i = 0; i < packages.count; ++i) {
            xci_saved |= formats[i] == INSTALL_XCI;
            error = install_package(job, packages.paths[i], formats[i]);
            if (error) {
                job->result = error;
                return;
            }
        }
        if (job->delete_nsp) {
            for (size_t i = 0; i < packages.count; ++i)
                if (formats[i] == INSTALL_NSP && unlink(packages.paths[i])) nsp_delete_failed = true;
        }
        archive_delete_failed = job->delete_rar && unlink(path) != 0;
        if (job->delete_rar && !archive_delete_failed) port_owner_remove_sidecar(path);
        port_files_copied = packages.has_port_files;
        port_files_kept = packages.kept != 0;
    } else if (job->install_after_download || job->local_install) {
        InstallFormat format = install_format(path);
        if (format == INSTALL_UNKNOWN) {
            job->result = "Файл збережено. NXLoad встановлює сумісні NSP та XCI.";
            return;
        }
        const char *error = install_package(job, path, format);
        if (error) {
            job->result = error;
            return;
        }
        xci_saved = format == INSTALL_XCI;
        nsp_delete_failed = format == INSTALL_NSP && job->delete_nsp && unlink(path) != 0;
    } else {
        return;
    }
    job->result = archive_delete_failed || nsp_delete_failed ?
        "Встановлено на microSD · не всі файли вдалося видалити" :
        port_files_kept ? "Порт встановлено · змінені тобою файли залишено" :
        port_files_copied ? "Порт встановлено · файли додано до папки switch" :
        xci_saved ? "Встановлено на microSD · XCI збережено" :
        job->delete_nsp ? "Встановлено на microSD · NSP видалено" : "Встановлено на microSD · NSP збережено";
    job->tls_detail[0] = 0;
}
