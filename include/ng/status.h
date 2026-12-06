#pragma once

typedef enum ngstatus {
    NGS_OK = 0,

    NGS_INVALID_PARAMETER  = 0x10000,
    NGS_FAILURE            = 0x10001,
    NGS_OUT_OF_MEMORY      = 0x10002,
    NGS_NOT_INITIALIZED    = 0x10003,
    NGS_NOT_ALLOCATED      = 0x10004,
    NGS_NO_USABLE_MEMORY   = 0x10005,
    NGS_MAPPING_FAILED     = 0x10006,
    NGS_EXPECTATION_FAILED = 0x10007,
    NGS_NOT_FOUND          = 0x10008,
    NGS_ALREADY_EXISTS     = 0x10009,
    NGS_CORRUPT            = 0x10010
} ngstatus_t;

const char *ngstatus_string(ngstatus_t status);
