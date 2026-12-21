.SUFFIXES:

QEMUFLAGS := -m 2G -serial stdio -smp sockets=1,cores=2,threads=1 -device virtio-rng-pci
TESTDISKDIR := $(BUILDDIR)/testdisk

.PHONY: test
test: $(BUILDDIR)/ovmf-nightly $(TESTDISKDIR)
	$(QEMU) \
		-drive if=pflash,unit=0,format=raw,file=$(BUILDDIR)/ovmf-nightly/ovmf-code-$(KARCH).fd,readonly=on \
		-drive if=pflash,unit=1,format=raw,file=$(BUILDDIR)/ovmf-nightly/ovmf-vars-$(KARCH).fd \
		-drive file=fat:rw:$(TESTDISKDIR) \
		$(QEMUFLAGS) $(AQEMUFLAGS)

.PHONY: test
test-rhw: $(BUILDDIR)/ovmf-nightly $(TESTDISKDIR)
	$(QEMU) \
		-accel kvm \
		-cpu host \
		-drive if=pflash,unit=0,format=raw,file=$(BUILDDIR)/ovmf-nightly/ovmf-code-$(KARCH).fd,readonly=on \
		-drive if=pflash,unit=1,format=raw,file=$(BUILDDIR)/ovmf-nightly/ovmf-vars-$(KARCH).fd \
		-drive file=fat:rw:$(TESTDISKDIR) \
		$(QEMUFLAGS) $(AQEMUFLAGS)

.PHONY: test
test-dbg: $(BUILDDIR)/ovmf-nightly $(TESTDISKDIR)
	$(QEMU) \
		-drive if=pflash,unit=0,format=raw,file=$(BUILDDIR)/ovmf-nightly/ovmf-code-$(KARCH).fd,readonly=on \
		-drive if=pflash,unit=1,format=raw,file=$(BUILDDIR)/ovmf-nightly/ovmf-vars-$(KARCH).fd \
		-drive file=fat:rw:$(TESTDISKDIR) \
		-d int \
		-no-reboot -no-shutdown \
		$(QEMUFLAGS) $(AQEMUFLAGS)

$(BUILDDIR)/ovmf-nightly:
	mkdir -p $(dir $@)
	cd $(BUILDDIR) && curl -L https://github.com/roids-org/ovmf-nightly-builds/releases/download/nightly/ovmf.tar.gz | gunzip | tar -xf -

$(BUILDDIR)/limine-binary:
	mkdir -p $(dir $@)
	rm -rf $@
	cd $(BUILDDIR) && curl -L https://github.com/Limine-Bootloader/Limine/releases/latest/download/limine-binary.tar.gz | gunzip | tar -xf -

# lld can't set the OSABI, so ELFOSABI_NEWGOATKM (43) is patched in afterwards.
TESTMODCFLAGS := -O2 -Wall -Wextra -std=c2y -fdefer-ts -ffreestanding -fPIC \
	-fno-stack-protector -mno-red-zone -mno-80387 -mno-mmx -mno-sse -mno-sse2 \
	-target x86_64-unknown-none-elf -I $(INCLUDEDIR)

TESTMODS := $(BUILDDIR)/test/module-hello.ngk $(BUILDDIR)/test/virtio-rng-test.ngk

$(BUILDDIR)/test/%.ngk: test/%.c
	mkdir -p $(dir $@)
	$(CC) $(TESTMODCFLAGS) -c $< -o $@.o
	$(LD) -shared -nostdlib -z now -z max-page-size=0x1000 -o $@ $@.o
	printf '\053' | dd of=$@ bs=1 seek=7 count=1 conv=notrunc status=none

# User programs are static PIEs: Newgoat doesn't load static executables.
TESTPROGCFLAGS := -O2 -Wall -Wextra -std=c2y -ffreestanding -fPIE -fno-stack-protector \
	-target x86_64-unknown-none-elf

TESTPROGS := $(BUILDDIR)/test/syscall-hello.elf

$(BUILDDIR)/test/%.elf: test/%.c
	mkdir -p $(dir $@)
	$(CC) $(TESTPROGCFLAGS) -c $< -o $@.o
	$(LD) -pie --no-dynamic-linker -nostdlib -z now -z max-page-size=0x1000 -e _start -o $@ $@.o

$(TESTDISKDIR): $(BUILDDIR)/limine-binary $(OUTPUT) limine.conf $(TESTMODS) $(TESTPROGS)
	rm -rf $(TESTDISKDIR)
	mkdir -p $(TESTDISKDIR)/EFI/BOOT
	cp -v $(BUILDDIR)/limine-binary/BOOT*.EFI $(TESTDISKDIR)/EFI/BOOT/
	cp -v limine.conf $(TESTDISKDIR)/EFI/BOOT/
	cp -v $(OUTPUT) $(TESTDISKDIR)/
	cp -v $(TESTMODS) $(TESTDISKDIR)/
	cp -v $(TESTPROGS) $(TESTDISKDIR)/

.PHONY: test-clean
test-clean:
	rm -rf $(TESTDISKDIR)

.PHONY: test-distclean
test-distclean: test-clean
# we don't have to do anything as the builddir is deleted by clean.