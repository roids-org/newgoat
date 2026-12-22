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
        case NGS_CORRUPT:
            return "The resource is corrupt";
        case NGS_UNSUPPORTED:
            return "The operation is unsupported";
        case NGS_NOT_READY:
            return "The resource isn't ready yet.";
        case NGS_DEPENDENCIES_UNMET:
            return "A dependency isn't online";
        case NGS_UNKNOWN:
            return "The resource is unknown";
        case NGS_ALREADY_LOADED:
            return "The resource is already loaded";
        case NGS_NOT_IMPLEMENTED:
            return "The operation isn't implemented";
        case NGS_ACCESS_DENIED:
            return "Access denied";
        case NGS_BUSY:
            return "The resource is in use";
        case NGS_TOO_MANY_LINKS:
            return "Too many symbolic links";
        case NGS_IS_A_DIRECTORY:
            return "The resource is a directory";
        case NGS_NOT_A_DIRECTORY:
            return "The resource isn't a directory";

        case NGS_EXEC_NOT_MATCHING:
            return "The executable is not a match for this executable loader.";
        case NGS_EXEC_WRONG_ARCH:
            return "The executable is not built for this machine's "
                   "architecture.";
        case NGS_EXEC_UNSUPPORTED_FMT:
            return "The executable's format isn't supported by the executable "
                   "loader.";
        case NGS_EXEC_INVALID_FMT:
            return "The executable is invalid.";

        default:
            return "An unknown error occurred";
    }
}
