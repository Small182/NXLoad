#ifndef NXLOAD_PLATFORM_THREAD_H
#define NXLOAD_PLATFORM_THREAD_H

#include <stdbool.h>
#include <switch.h>

/* Worker threads, split out of main.c. start_worker() creates and starts a
 * thread (128 KiB stack, WORKER_PRIORITY, any core) and returns false if it
 * could not. wait_for_thread() is defined in ui/frame.c: it waits for the exit
 * of a thread and keeps drawing the update spinner while the app is closing
 * for a self-update. */
bool start_worker(Thread *thread, ThreadFunc function, void *arg);
void wait_for_thread(Thread *thread);

#endif
