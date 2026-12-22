---
icon: fontawesome/solid/book
---

# Technical Documentation *Librarby*[^1]

A collection of specs. Mainly used for AI agents, but you can use it to have resources for writing your own OS.

## Processor Architecture

- Intel® 64 and IA-32 Architectures Software Developer's Manuals (Intel SDM): https://cdrdv2-public.intel.com/929349/325462-093-sdm-vol-1-2abcd-3abcd-4.pdf
- AMD64 Architecture Programmer's Manual, Volume 2: System Programming: [https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/programmer-references/24593.pdf](https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/programmer-references/24593.pdf)
- The RISC-V Instruction Set Manual, Volume I: Unprivileged Architecture: [https://docs.riscv.org/reference/isa/_attachments/riscv-unprivileged.pdf](https://docs.riscv.org/reference/isa/_attachments/riscv-unprivileged.pdf)
- The RISC-V Instruction Set Manual, Volume II: Privileged Architecture: [https://docs.riscv.org/reference/isa/_attachments/riscv-privileged.pdf](https://docs.riscv.org/reference/isa/_attachments/riscv-privileged.pdf)

## Interrupt stuff

- Advanced Programmable Interrupt Controller (OSDev Wiki): https://osdev.wiki/APIC

- RISC-V Platform-Level Interrupt Controller (PLIC) Specification: [https://docs.riscv.org/reference/plic/](https://docs.riscv.org/reference/plic/)

- RISC-V Advanced Interrupt Architecture (AIA) Specification: [https://docs.riscv.org/reference/aia/](https://docs.riscv.org/reference/aia/)

## Timers

- IA-PC HPET (High Precision Event Timers) Specification 1.0a: [https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/software-developers-hpet-spec-1-0a.pdf](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/software-developers-hpet-spec-1-0a.pdf)

## Platform Architecture

- RISC-V IOMMU Architecture Specification: [https://docs.riscv.org/reference/iommu/](https://docs.riscv.org/reference/iommu/)

## Boot & Firmware

- Limine Boot Protocol: [https://github.com/limine-bootloader/limine-protocol/blob/trunk/PROTOCOL.md](https://github.com/limine-bootloader/limine-protocol/blob/trunk/PROTOCOL.md)
- Limine Configuration File (v12.x): [https://github.com/Limine-Bootloader/Limine/blob/v12.x/CONFIG.md](https://github.com/Limine-Bootloader/Limine/blob/v12.x/CONFIG.md)
- UEFI Specification 2.11: [https://uefi.org/specs/UEFI/2.11/](https://uefi.org/specs/UEFI/2.11/)
- ACPI Specification 6.6: [https://uefi.org/specs/ACPI/6.6/](https://uefi.org/specs/ACPI/6.6/)
- Devicetree Specification v0.4: https://github.com/devicetree-org/devicetree-specification/releases/download/v0.4/devicetree-specification-v0.4.pdf
- RISC-V Supervisor Binary Interface Specification (SBI) v3.0: [https://docs.riscv.org/reference/sbi/v3.0/index.html](https://docs.riscv.org/reference/sbi/v3.0/index.html)

## Executable Formats & ABI

- ELF Object File Format — Generic ABI (gABI): [https://gabi.xinuos.com/](https://gabi.xinuos.com/)
- System V Application Binary Interface — AMD64 Architecture Processor Supplement: [https://gitlab.com/x86-psABIs/x86-64-ABI](https://gitlab.com/x86-psABIs/x86-64-ABI)
- RISC-V ABIs Specification (RISC-V ELF psABI): [https://riscv-non-isa.github.io/riscv-elf-psabi-doc/](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/)

## Language Standards

- ISO/IEC 9899:202y — Programming Laguages: C (C2Y, Working Draft N3854): https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3854.pdf
- ISO/IEC 9899:2024 — Programming Languages: C (C23, Working Draft N3220): https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3220.pdf
- ECMA-48: Control Functions for Coded Character Sets: https://ecma-international.org/publications-and-standards/standards/ecma-48/

## Bus & Device Interfaces

- PCI Express overview (OSDev Wiki): https://osdev.wiki/wiki/PCI_Express
- Virtual I/O Device (VIRTIO) Specification 1.4: [https://docs.oasis-open.org/virtio/virtio/v1.4/virtio-v1.4.html](https://docs.oasis-open.org/virtio/virtio/v1.4/virtio-v1.4.html)
- NVM Express Base Specification: [https://nvmexpress.org/specification/nvm-express-base-specification/](https://nvmexpress.org/specification/nvm-express-base-specification/)

## File Systems

- Vnodes: An Architecture for Multiple File System Types in Sun UNIX (S. R. Kleiman): [https://www.cs.fsu.edu/~awang/courses/cop5611_s2022/vnode.pdf](https://www.cs.fsu.edu/~awang/courses/cop5611_s2022/vnode.pdf)
- cpio(5), the cpio archive formats (FreeBSD File Formats Manual): [https://man.freebsd.org/cgi/man.cgi?query=cpio&sektion=5](https://man.freebsd.org/cgi/man.cgi?query=cpio&sektion=5)

## System Call Interfaces

- Error numbers (FreeBSD `sys/errno.h`): [https://github.com/freebsd/freebsd-src/blob/main/sys/sys/errno.h](https://github.com/freebsd/freebsd-src/blob/main/sys/sys/errno.h)
- Open flags (FreeBSD `sys/fcntl.h`): [https://github.com/freebsd/freebsd-src/blob/main/sys/sys/fcntl.h](https://github.com/freebsd/freebsd-src/blob/main/sys/sys/fcntl.h)

## Fonts & Terminal

- PC Screen Font (OSDev Wiki): https://osdev.wiki/PC_Screen_Font
- PC Screen Font (Wikipedia): https://en.wikipedia.org/wiki/PC_Screen_Font

## Cryptography

- RFC 8439 — ChaCha20 and Poly1305 for IETF Protocols: [https://www.rfc-editor.org/rfc/rfc8439](https://www.rfc-editor.org/rfc/rfc8439)
- Fast-key-erasure random-number generators (D. J. Bernstein): [https://blog.cr.yp.to/20170723-random.html](https://blog.cr.yp.to/20170723-random.html)

## Footnotes
[^1]: <img src="https://undertale.wiki/images/Sans_overworld.png" alt="Sans" width="32">