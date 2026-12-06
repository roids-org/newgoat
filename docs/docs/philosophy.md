---
icon: fontawesome/regular/lightbulb
---

Newgoat's philosophy is defined around 4 pillars:

## :fontawesome-solid-leaf:⠀Lightweightness

The kernel should be lightweight, while keeping essential components inside the kernel, for example hardware drivers.

Some components might be moved (entirely or partly) to the userland for lightweightness or security.

Microkernels, in their goal of being as lightweight as possible, try to move hardware drivers to userland: this may create responsiveness & performance issues depending on how the kernel is built.

### Examples
- A random number generator: Split between kernel mode (the seeder) and userland (the "extender" part)
- A graphics driver: Split between kernel mode (hardware communication & resource allocation) & userland (OpenGL/Vulkan ICDs). Modern OSes do this: Windows (with WDDM and their D3D UMDs), Linux & some BSDs (with KMS/DRM in kernel mode and Mesa in userland)
- Storage & filesystem drivers: Keep in kernel mode. Microkernels love putting them in userland but this might cause responsiveness issues depending on how their stack is made.

## :fontawesome-solid-seedling:⠀Self-sufficiency

The kernel should be able to boot by itself, without any required stuff (except the bootloader).

Some OSes (such as most GNU/Linux distributions) use initial ramdisks (initrds) to be able to decrypt LUKS partitions, load filesystem drivers in the kernel in case they're built as external modules (which shouldn't be done in the first place), etc.

This creates a problem though, as forgetting to pass it to the kernel via the bootloader makes the kernel unable to start the whole system.

## :fontawesome-solid-scale-balanced:⠀Performance / security balance

Some kernels include excessive protection mechanisms, such as Kernel Page Table Isolation (to separate the kernel pagemap from userland processes' pagemaps) in order to mitigate Meltdown (which wasn't even known to be exploited outside of controlled environments), however, this causes performance issues (especially on systems that were released before Meltdown was discovered) and bypasses the MMU's ability to have kernel pages & user pages mapped in the same pagemap.

It is for this reason that the kernel should keep a balance between performance & security, by not having excessive protection mechanisms as well as "performance-over-security" mechanisms.

A protection mechanism's excessiveness should be mesured with multiple criteria.

## :fontawesome-solid-magnifying-glass:⠀Code

The kernel should consist of code that is readable and auditable, and not a mess.

## Conclusion

This is only my (@raphm4044) vision of what a kernel should be.