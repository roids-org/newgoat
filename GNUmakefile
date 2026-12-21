.SUFFIXES:

KARCH        := amd64

SOURCEDIR    := source
INCLUDEDIR   := include
BUILDDIR     := build-$(KARCH)
TOOLCHAINDIR := toolchain

override OUTPUT := $(BUILDDIR)/newgoat

CC := clang
LD := ld.lld

CFLAGS := -g -O2 -pipe
CPPFLAGS :=
LDFLAGS :=

override CFLAGS += \
	-Wall \
	-Wextra \
	-std=c2y \
	-fdefer-ts \
	-ffreestanding \
	-fno-stack-protector \
	-fno-stack-check \
	-fno-omit-frame-pointer \
	-fno-lto \
	-fno-PIC \
	-ffunction-sections \
	-fdata-sections

override CPPFLAGS := \
	-I $(INCLUDEDIR) \
	$(CPPFLAGS) \
	-MMD \
	-MP

override LDFLAGS += \
	-nostdlib \
	-static \
	--gc-sections \
	-T $(TOOLCHAINDIR)/$(KARCH).lds


# Import the ISA-specific toolchain extension
include $(TOOLCHAINDIR)/$(KARCH).mk

override SRCFILES := $(shell find -L $(SOURCEDIR) \
	\( -type d -path '$(SOURCEDIR)/arch/*' ! -path '$(SOURCEDIR)/arch/*/*' ! -name $(KARCH) -prune \) \
	-o -type f -print 2>/dev/null | LC_ALL=C sort)
override CFILES      := $(filter %.c,$(SRCFILES))
override ASFILES     := $(filter %.S,$(SRCFILES))
override OBJ         := $(addprefix $(BUILDDIR)/,$(CFILES:.c=.c.o) $(ASFILES:.S=.S.o))
override HEADER_DEPS := $(addprefix $(BUILDDIR)/,$(CFILES:.c=.c.d) $(ASFILES:.S=.S.d))

# Default target. This must come first, before header dependencies.
.PHONY: all
all: $(OUTPUT)

# Include header dependencies.
-include $(HEADER_DEPS)

include test.mk

$(INCLUDEDIR)/limine.h:
	curl -o $@ -L https://raw.githubusercontent.com/Limine-Bootloader/limine-protocol/refs/heads/trunk/include/limine.h

# lld can't set the OSABI, so ELFOSABI_NEWGOATK (42) is patched in afterwards.
$(OUTPUT): $(TOOLCHAINDIR)/$(KARCH).lds $(OBJ)
	mkdir -p "$(dir $@)"
	$(LD) $(LDFLAGS) $(OBJ) -o $@
	printf '\052' | dd of=$@ bs=1 seek=7 count=1 conv=notrunc status=none

$(BUILDDIR)/%.c.o: %.c include/limine.h
	mkdir -p "$(dir $@)"
	$(CC) $(CFLAGS) $(CPPFLAGS) -c $< -o $@

$(BUILDDIR)/%.S.o: %.S include/limine.h
	mkdir -p "$(dir $@)"
	$(CC) $(CFLAGS) $(CPPFLAGS) -c $< -o $@

# Remove object files and the final executable.
.PHONY: clean
clean: test-clean
	rm -rf $(BUILDDIR)

# Remove everything built and generated including downloaded dependencies.
.PHONY: distclean
distclean: clean test-distclean
	rm -rf .deps-obtained .cache compile_commands.json freestanding-c-hdrs cc-runtime limine-protocol