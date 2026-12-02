---
icon: fontawesome/solid/memory
---

# Drivers
Newgoat needs to have drivers in order to provide a bridge between userland software and hardware.

## In the kernel
=== "Interrupt controllers"

    - AMD64 xAPIC (ACPI MADT discovery, I/O APIC routing, ISA interrupt overrides)
    - Calibrated BSP LAPIC periodic timer (1 ms tick, ACPI PM timer reference)
    - Registered interrupt handlers must call `apic_eoi()` after servicing the IRQ.
    - `apic_timer_ticks()` reports elapsed timer interrupts after periodic mode starts.

=== "UART"

    - National Semiconductor 16550A
    - x86 COMx UART (x86-only)

## Planned
=== "Interrupt controllers"

    - x2APIC
    - Per-CPU LAPIC timers and broader timekeeping API
    - SMP interrupt-controller setup

=== "Bus"

    - USB
    - PCI Express via MMIO
    - VirtIO
    - QEMU fwcfg

=== "UART"

    - ARM PL011
    
=== "Keyboard & Mouse"

    - HID
    - VirtIO
    - PS2 (x86-only)
    
=== "GPU"

    - VirtIO (VirGL & Venus & No HW accel, modesetting/render/compute/present)
    - QXL (modesetting/present)
    - Bochs (modesetting/present)
    - EFI GOP (present)
    - Ramfb (modesetting/present)
    - Intel (modesetting/render/compute/present)
    - AMD (modesetting/render/compute/present)
    
=== "Network"

    - Intel E1000
    - RTL8139
    - VirtIO