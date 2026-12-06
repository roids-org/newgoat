---
icon: fontawesome/solid/memory
---

# Drivers
Newgoat needs to have drivers in order to provide a bridge between userland software and hardware.

## In the kernel
=== ":fontawesome-solid-pause:⠀Interrupt controllers"

    - amd64 APIC (xAPIC/x2APIC)

=== ":fontawesome-solid-terminal:⠀UART"

    - National Semiconductor 16550A
    - x86 COMx UART (x86-only)

## Planned
=== ":material-bus: Bus"

    - USB
    - PCI Express via MMIO
    - VirtIO
    - QEMU fwcfg

=== ":fontawesome-solid-terminal:⠀UART"

    - ARM PL011
    
=== ":material-mouse:⠀Keyboard & Mouse"

    - HID
    - VirtIO
    - PS2 (x86-only)
    
=== ":fontawesome-solid-cube:⠀GPU"
    - VirtIO (VirGL & Venus & No HW accel, modesetting/render/compute/present)
    - QXL (modesetting/present)
    - Bochs (modesetting/present)
    - EFI GOP (present)
    - Ramfb (modesetting/present)
    - Intel (modesetting/render/compute/present)
    - AMD (modesetting/render/compute/present)
    
=== ":fontawesome-solid-network-wired:⠀Network"

    - Intel E1000
    - RTL8139
    - VirtIO