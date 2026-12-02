#pragma once

#include <ng/status.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct vt {
    char driver_name[32];

    // Given by the VT manager
    int idx;

    ngstatus_t (*init)(struct vt *self);
    ngstatus_t (*destroy)(struct vt *self);

    ngstatus_t (*activate)(struct vt *self);
    ngstatus_t (*deactivate)(struct vt *self);

    ngstatus_t (*putc)(struct vt *self, uint32_t c);
    ngstatus_t (*puts)(struct vt *self, char *s);

    struct vt *next; // Next VT.

    // The VT structure may be extended with additional data by VT drivers
} vt_t;

ngstatus_t vt_init(void);
ngstatus_t vt_register(vt_t *vt);
ngstatus_t vt_activate(vt_t *vt);
vt_t *vt_get_list_root(void);
ngstatus_t vt_putc(uint32_t c);
ngstatus_t vt_puts(char *s);