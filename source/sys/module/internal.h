#pragma once

#include <ng/module.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <stdbool.h>

// The list starts with the kernel, which is never removed.
extern ngmodule_t  module_kernel;
extern bool        module_kernel_ready;
extern ngmodule_t *module_tail;
extern spinlock_t  module_lock;

ngmodule_t *module_find_locked(const char *name);
bool        module_depends_on(const ngmodule_desc_t *desc, const char *name);
ngstatus_t  module_check_desc(const ngmodule_desc_t *desc);
ngstatus_t  module_check_deps_locked(const ngmodule_desc_t *desc);
void        module_insert_locked(ngmodule_t *module);

ngstatus_t module_start_boot_modules();
