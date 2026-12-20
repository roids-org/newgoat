#include <ng/log.h>
#include <ng/modm.h>
#include <ng/status.h>

#define KLOG_COMPONENT "m/module-hello"

static ngstatus_t hello_init() {
    klinfo("Hello from a dynamic kernel module!");
    return NGS_OK;
}

[[gnu::used, gnu::section(".ng_module")]]
static const ng_module_t ng_module = {
    .name = "module-hello",
    .init = hello_init,
};
