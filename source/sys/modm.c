#include <ng/log.h>
#include <ng/modm.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/sys/modm"

extern const ng_module_t *__ng_modules_start[];
extern const ng_module_t *__ng_modules_end[];

void modm_init_allbuiltin() {
    for (const ng_module_t **module = __ng_modules_start;
         module < __ng_modules_end;
         module++) {
        if (!(*module)->init())
            klerrr("Failed to initialize module.");
    }
}