# Newgoat
The CORE.

## What is it?
Newgoat is the UNIX-like kernel of the Roids operating system for AMD64 computers & VMs.

## Build it!
Building Newgoat is **really really simple** 

Install GNU make, curl, LLVM with Clang and LLD (latest version as the kernel uses unreleased C2Y), and QEMU...

... and you're ready to run Newgoat using: `make test` (or `gmake` if you're running a non-Linux UNIX-like system like FreeBSD)

## Credits
The Newgoat kernel depends on these projects:

- [gh:blake3-team/blake3](https://github.com/BLAKE3-team/BLAKE3): The reference BLAKE3 C implementation, found [here](source/sec/rng/blake3/)
- [gh:fcambus/spleen](https://github.com/fcambus/spleen): The virtual terminal's default [font](source/dev/vt/gfxvt/spleen-8x16.psfu)
- [gh:mpaland/printf](https://github.com/mpaland/printf): The kernel's printf implementation.
- [gh:Limine-Bootloader](https://github.com/Limine-Bootloader): For booting the kernel. We're planning on replacing it by an in-house loader.
- [musl libc](https://git.musl-libc.org/cgit/musl): ELF header in [include/elf.h](include/elf.h)
- [Zensical](https://zensical.org): The [kernel documentation](https://roids-org.github.io/newgoat)'s generator

### Honorable Mention
Valca Laurinyev

The new Roids was born as a merge between his OS project and my (@raphm4044) OS project, 
but unfortunately he lost interest in OS development.

## License
Newgoat's source code (excluding external components mentioned above) is available under the BSD-2-Clause license