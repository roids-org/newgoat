#include <ng/abort.h>
#include <ng/mm/baseops.h>
#include <ng/mm/heap.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/mm/vaa.h>
#include <ng/mm.h>
#include <ng/module.h>
#include <ng/status.h>

ngstatus_t mm_init() {
    ngstatus_t status;
    if ((status = pmm_init()) != NGS_OK) return status;

    if ((status = mmu_init()) != NGS_OK) return status;

    uint64_t pm_end;
    if ((status = pmm_get_range(nullptr, &pm_end)) != NGS_OK) return status;

    auto kernel = module_get_kernel();
    if (!kernel) return NGS_NOT_INITIALIZED;


    void *vaa_page;
    if ((status = pmm_alloc_pages(1, &vaa_page)) != NGS_OK) return status;

    vaa_kernel_ctx = hhdmptr(vaa_page);
    status = vaa_init(vaa_kernel_ctx, 
        align_up(hhdm(pm_end), PAGE_SIZE_4K), 
        kernel->vbase);
    if (status != NGS_OK) return status;

    return NGS_OK;
}
