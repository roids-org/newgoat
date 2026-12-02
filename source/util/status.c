#include <ng/status.h>

const char *ngstatus_string(ngstatus_t status) {
    switch (status) {
        case NGS_OK:
            return "Success";
        case NGS_INVALID_PARAMETER:
            return "An invalid parameter was provided";
        case NGS_FAILURE:
            return "The operation failed";
        case NGS_OUT_OF_MEMORY:
            return "The system ran out of memory";
        case NGS_NOT_INITIALIZED:
            return "The subsystem has not been initialized";
        case NGS_NOT_ALLOCATED:
            return "The requested resource is not allocated";
        case NGS_NO_USABLE_MEMORY:
            return "No usable memory is available";
        case NGS_MAPPING_FAILED:
            return "A memory mapping operation failed";
        case NGS_EXPECTATION_FAILED:
            return "An expected condition was false";
        case NGS_NOT_FOUND:
            return "The requested resource was not found";
        case NGS_ALREADY_EXISTS:
            return "The requested resource already exists";
        default:
            return "An unknown error occurred";
    }
}
