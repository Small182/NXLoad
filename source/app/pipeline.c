#include "pipeline.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "install.h"
#include "port_ledger.h"
#include "unpack.h"
#include "net_failure.h"
#include "language.h"
#include "platform/log.h"

#define LOCAL_FILE_MISSING_TEXT "Файлу %.150s більше немає в «Збережені»"
#define INSTALL_NO_SPACE_TEXT "На microSD бракує місця для встановлення. Звільни місце · A — продовжити"

/* An unpack or install step failed. An exit during it (pause_requested) or a
   full card keeps the item queued as a local request (queue.c), so A resumes
   it from the saved file; anything else is final. */
static void stage_failed(FichierJob *job, const char *error) {
    job->result = error;
    if (atomic_load(&job->cancelled)) {
        job->keep_queued = atomic_load(&job->pause_requested);
    } else if (!strcmp(error, INSTALL_ERROR_NO_SPACE)) {
        job->keep_queued = true;
        job->result = INSTALL_NO_SPACE_TEXT;
    } else if (!strcmp(error, NXLOAD_STORAGE_FULL)) {
        job->keep_queued = true;
        job->result = NET_TEXT_STORAGE;
    }
    if (job->keep_queued) log_error("local step kept in the queue: %s", error);
}

/* DEF-32: install_package's result; its error text carries the rc (install.c). */
static void log_install(const char *error) {
    if (error) log_error("install failed: %.*s", log_cut(error, 72), error);
    else log_info("install done");
}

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
    } else {
        struct stat saved;
        if (stat(path, &saved) || !S_ISREG(saved.st_mode)) {
            const char *name = strrchr(path, '/');
            snprintf(job->message, sizeof(job->message), tr(LOCAL_FILE_MISSING_TEXT), name ? name + 1 : path);
            job->result = job->message;
            log_error("saved file for the queued step is gone");
            return;
        }
    }
    // Archive and installation I/O share the console with the active game card.
    svcSetThreadPriority(threadGetCurHandle(), STORAGE_WORKER_PRIORITY);
    fsSetPriority(FsPriority_Low);
    bool archive_delete_failed = false, nsp_delete_failed = false, port_files_copied = false, xci_saved = false;
    bool port_files_kept = false;
    if (job->local_unpack || archive_name(path) || archive_signature(path)) {
        job->stage_archive = true; // read by the main thread once unpacking is set
        UnpackedPackages packages = {0};
        log_info("unpack start%s", job->local_unpack ? ": saved archive" : "");
        const char *error = unpack_archive(job, path, NXLOAD_DOWNLOAD_DIR, &packages);
        if (error) {
            log_error("unpack failed: %.*s", log_cut(error, 60), error);
            stage_failed(job, error);
            return;
        }
        log_info("unpack done: %zu packages%s", packages.count, packages.has_port_files ? ", port files" : "");
        if (!job->install_after_download) {
            bool delete_archive = job->delete_rar && !packages.has_port_files;
            archive_delete_failed = delete_archive && unlink(path) != 0;
            if (delete_archive && !archive_delete_failed) port_owner_remove_sidecar(path);
            job->result = archive_delete_failed ? "Розпаковано · не вдалося видалити архів" :
                          delete_archive ? "Архів розпаковано й видалено" : "Архів розпаковано й збережено";
            unpacked_packages_free(&packages);
            return;
        }
        // On the heap with the paths: a worker stack (128 KiB) cannot hold the archive limit.
        InstallFormat *formats = calloc(packages.count, sizeof(*formats));
        if (!formats) {
            unpacked_packages_free(&packages);
            log_error("install: no memory for %zu package formats", packages.count);
            stage_failed(job, "Бракує пам’яті для встановлення");
            return;
        }
        for (size_t i = 0; i < packages.count; ++i) {
            formats[i] = install_format(packages.paths[i]);
            if (formats[i] == INSTALL_UNKNOWN) {
                free(formats);
                unpacked_packages_free(&packages);
                job->result = "Архів розпаковано. Для NSZ і XCZ використовуй DBI.";
                return;
            }
        }
        for (size_t i = 0; i < packages.count; ++i) {
            xci_saved |= formats[i] == INSTALL_XCI;
            log_info("install start: %s %zu of %zu", formats[i] == INSTALL_XCI ? "XCI" : "NSP", i + 1, packages.count);
            error = install_package(job, packages.paths[i], formats[i]);
            log_install(error);
            if (error) {
                free(formats);
                unpacked_packages_free(&packages);
                stage_failed(job, error);
                return;
            }
        }
        // INST-1: a parts summary names one package; an archive of several keeps the plain text.
        if (packages.count > 1) job->install_summary = false;
        if (job->delete_nsp) {
            for (size_t i = 0; i < packages.count; ++i)
                if (formats[i] == INSTALL_NSP && unlink(packages.paths[i])) nsp_delete_failed = true;
        }
        archive_delete_failed = job->delete_rar && unlink(path) != 0;
        if (job->delete_rar && !archive_delete_failed) port_owner_remove_sidecar(path);
        port_files_copied = packages.has_port_files;
        port_files_kept = packages.kept != 0;
        free(formats);
        unpacked_packages_free(&packages);
    } else if (job->install_after_download || job->local_install) {
        InstallFormat format = install_format(path);
        if (format == INSTALL_UNKNOWN) {
            job->result = "Файл збережено. NXLoad встановлює сумісні NSP та XCI.";
            return;
        }
        log_info("install start: %s%s", format == INSTALL_XCI ? "XCI" : "NSP", job->local_install ? ", saved file" : "");
        const char *error = install_package(job, path, format);
        log_install(error);
        if (error) {
            stage_failed(job, error);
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
        job->install_summary ? job->message :
        xci_saved ? "Встановлено на microSD · XCI збережено" :
        job->delete_nsp ? "Встановлено на microSD · NSP видалено" : "Встановлено на microSD · NSP збережено";
    job->tls_detail[0] = 0;
}
