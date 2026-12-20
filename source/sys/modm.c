#include <ng/log.h>
#include <ng/modm.h>
#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/sys/modm"

extern const ng_module_t *__ng_modules_start[];
extern const ng_module_t *__ng_modules_end[];

void modm_init_allbuiltin() {
    for (const ng_module_t **module = __ng_modules_start;
         module < __ng_modules_end;
         module++) {
        if (!*module) {
            klerrr("Skipping null module entry");
            continue;
        }

        auto name = (*module)->name ? (*module)->name : "(unnamed)";

        if (!(*module)->init) {
            klerrr("Module %s has no init function", name);
            continue;
        }

        auto status = (*module)->init();
        if (status != NGS_OK) {
            klerrr("Failed to initialize module %s: %s",
                   name, ngstatus_string(status));
            continue;
        }

        klverb("Initialized module %s", name);
    }
}
