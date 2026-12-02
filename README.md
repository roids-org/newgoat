# Newgoat
The CORE.

## What is it?
Newgoat is the UNIX-like [millikernel](MILLIKERNEL) of the Roids operating system for RISC-V 64, AMD64 and ARM v8/v9 computers & VMs.

## Credits
The Newgoat kernel couldn't exist without:

- [gh:fcambus/spleen](https://github.com/fcambus/spleen): The virtual terminal's default font
- [gh:mpaland/printf](https://github.com/mpaland/printf): Used as the kernel's printf implementation.
- [gh:Limine-Bootloader](https://github.com/Limine-Bootloader): For booting the kernel. We're planning on replacing it by an in-house loader.
- [libfdt](https://git.kernel.org/pub/scm/utils/dtc/dtc.git/tree/): For parsing the Flattened Device Trees.
- [musl libc](https://git.musl-libc.org/cgit/musl): ELF header in [include/elf.h](include/elf.h)

### Honorable Mention
Valca Laurinyev