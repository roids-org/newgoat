override CFLAGS += \
	-target x86_64-unknown-none-elf \
	-m64 \
	-march=x86-64 \
	-mabi=sysv \
	-mno-80387 \
	-mno-mmx \
	-mno-sse \
	-mno-sse2 \
	-mno-red-zone \
	-mcmodel=kernel

override LDFLAGS += \
	-m elf_x86_64 \
	-z max-page-size=0x1000

override QEMU := qemu-system-x86_64

override AQEMUFLAGS := \
	-M q35 
