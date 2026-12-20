#include "amd64.h"

#define PIC1_CMD   0x20u
#define PIC1_DATA  0x21u
#define PIC2_CMD   0xA0u
#define PIC2_DATA  0xA1u
#define PIC_ICW1_INIT 0x11u
#define PIC_ICW4_8086 0x01u

void pic_disable() {
    outb(PIC1_CMD, PIC_ICW1_INIT);
    io_wait();
    outb(PIC2_CMD, PIC_ICW1_INIT);
    io_wait();

    outb(PIC1_DATA, 0x20);
    io_wait();
    outb(PIC2_DATA, 0x28);
    io_wait();

    outb(PIC1_DATA, 0x04);
    io_wait();
    outb(PIC2_DATA, 0x02);
    io_wait();

    outb(PIC1_DATA, PIC_ICW4_8086);
    io_wait();
    outb(PIC2_DATA, PIC_ICW4_8086);
    io_wait();

    outb(PIC1_DATA, 0xFF);
    outb(PIC2_DATA, 0xFF);
}
