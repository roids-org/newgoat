# Millikernel
Newgoat is a millikernel: a type of operating system kernel built around 4 pillars:

1. The kernel is kept as lightweight as possible while leaving essential components 
   inside (e.g., most hardware drivers). For example, the random number generator is split
   into 2 parts with the "extender" running in userland and the "seeder" running in kernel 
   mode. In practice, a millikernel is heavier than a microkernel while being lighter than
     a monolithic kernel.

2. The kernel is self-sufficient, meaning it should be able to boot by itself without any 
     external & required stuff, unlike major OSes such as Windows, most Linux distros, macOS 
     and BSDs except OpenBSD.

3. The kernel must maintain a good balance between performance & security. For example,
     performance-killing security measures like Kernel Page Table Isolation are thrown
     out of the OS.

4. The kernel is made of readable, non-spaghetti & auditable code.

This is only my vision of what a kernel should be.