#define _GNU_SOURCE
#include "keyboard.h"

#include <string.h>
#include <switch.h>

#include "language.h"
#include "platform/log.h"

bool keyboard(char *out, size_t capacity, const char *title, const char *guide, const char *button) {
    SwkbdConfig config;
    if (R_FAILED(swkbdCreate(&config, 0))) return false;
    swkbdConfigMakePresetDefault(&config);
    /* The preset sets SwkbdType_QWERTY (Latin layouts only); Normal follows the system language. */
    swkbdConfigSetType(&config, SwkbdType_Normal);
    swkbdConfigSetHeaderText(&config, tr(title));
    swkbdConfigSetGuideText(&config, tr(guide));
    swkbdConfigSetOkButtonText(&config, tr(button));
    swkbdConfigSetInitialText(&config, out);
    swkbdConfigSetStringLenMax(&config, capacity - 1);
    char value[2048];
    Result rc = swkbdShow(&config, value, capacity);
    swkbdClose(&config);
    if (R_FAILED(rc)) {
        log_info("keyboard: closed without text (rc 0x%x)", (unsigned)rc);
        return false;
    }
    const char *start = value + strspn(value, " \t\r\n");
    size_t length = strlen(start);
    while (length && strchr(" \t\r\n", start[length - 1])) --length;
    memcpy(out, start, length);
    out[length] = 0;
    log_info("keyboard: %zu bytes", length);
    return true;
}
