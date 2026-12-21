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

$(TESTDISKDIR): $(BUILDDIR)/limine-binary $(OUTPUT) limine.conf
	rm -rf $(TESTDISKDIR)
	mkdir -p $(TESTDISKDIR)/EFI/BOOT
	cp -v $(BUILDDIR)/limine-binary/BOOT*.EFI $(TESTDISKDIR)/EFI/BOOT/
	cp -v limine.conf $(TESTDISKDIR)/EFI/BOOT/
	cp -v $(OUTPUT) $(TESTDISKDIR)/

.PHONY: test-clean
test-clean:
	rm -rf $(TESTDISKDIR)

.PHONY: test-distclean
test-distclean: test-clean
# we don't have to do anything as the builddir is deleted by clean.