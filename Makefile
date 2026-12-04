#
# Makefile for libphoenix
#
# Copyright 2018, 2019, 2024 Phoenix Systems
#
# %LICENSE%
#

SIL ?= @
MAKEFLAGS += --no-print-directory

include ../phoenix-rtos-build/Makefile.common

# establish sysroot
SYSROOT := $(shell $(CC) $(CFLAGS) -print-sysroot)
MULTILIB_DIR := $(shell $(CC) $(CFLAGS) -print-multi-directory)
LIBC_INSTALL_DIR := $(SYSROOT)/lib/$(MULTILIB_DIR)
LIBC_INSTALL_NAMES := libc.a libm.a libg.a libpthread.a libubsan.a
HEADERS_INSTALL_DIR := $(SYSROOT)/usr/include
LIBNAME := libphoenix.a

ifeq (,$(filter-out /,$(SYSROOT)))
$(error SYSROOT is not supported by the toolchain. Use cross-toolchain to compile.)
endif

CFLAGS += -Iinclude -fno-builtin-malloc

# FIXME: Find a proper way to provide different versions of libphoenix to projects
ifdef LIBPHOENIX_IO_NO_FLOAT
CFLAGS += -DIO_NO_FLOAT
endif

OBJS :=
# crt0.o should have all necessary initialization + call to main()
CRT0_OBJS := $(PREFIX_O)crt0-common.o

LIB_TARGETS := $(PREFIX_A)libphoenix.a $(PREFIX_A)crt0.o

ifneq (,$(findstring arm,$(TARGET_SUFF)))
  include arch/arm/Makefile
else ifneq (,$(findstring aarch64,$(TARGET_SUFF)))
  include arch/aarch64/Makefile
else
  include arch/$(TARGET_SUFF)/Makefile
endif

include ctype/Makefile
include err/Makefile
include errno/Makefile
include locale/Makefile
include libm/Makefile
include misc/Makefile
include net/Makefile
include netinet/Makefile
include posix/Makefile
include phoenix/Makefile
include pthread/Makefile
include regex/Makefile
include signal/Makefile
include stdio/Makefile
include stdlib/Makefile
include string/Makefile
include sys/Makefile
include syslog/Makefile
include termios/Makefile
include time/Makefile
include unistd/Makefile
include wchar/Makefile
include ubsan/Makefile

#include test/Makefile
LIBM_FEATURE_CONFIG_IN := libm/include/libm_feature_config.h.in
LIBM_FEATURE_CONFIG := $(BUILD_DIR)/include/libm_feature_config.h

LIBM_CFG_WANT_COMPLEX := $(if $(filter y,$(LIBM_WANT_COMPLEX)),\#define LIBMCS_WANT_COMPLEX 1,\#undef LIBMCS_WANT_COMPLEX)
LIBM_CFG_FPU_DAZ := $(if $(filter y,$(LIBM_LIBMCS_DAZ)),\#define LIBMCS_FPU_DAZ 1,\#undef LIBMCS_FPU_DAZ)
LIBM_CFG_MATH_ERRHANDLING := $(if $(filter y,$(LIBM_USE_LIBMCS)),\#define math_errhandling 0,\#define math_errhandling MATH_ERRNO)

$(LIBM_FEATURE_CONFIG): $(LIBM_FEATURE_CONFIG_IN) FORCE
	@mkdir -p $(@D)
	$(SIL)$(SED) -e 's|\#undef LIBMCS_WANT_COMPLEX|$(LIBM_CFG_WANT_COMPLEX)|' \
		-e 's|\#undef LIBMCS_FPU_DAZ|$(LIBM_CFG_FPU_DAZ)|' \
		-e 's|\#define math_errhandling MATH_ERRNO|$(LIBM_CFG_MATH_ERRHANDLING)|' "$<" > "$@.tmp"
	$(SIL)if cmp -s "$@.tmp" "$@"; then \
		rm -f "$@.tmp"; \
	else \
		printf "GEN %-24s\n" "$(@F)"; \
		mv "$@.tmp" "$@"; \
	fi
	$(SIL)rm -f $(dir $(LIBM_FEATURE_CONFIG_IN))libm_feature_config.h

FORCE:

all: $(LIB_TARGETS)

# SBOM metadata fragment
NAME := libphoenix
SBOM_TYPE := static-lib
SBOM_ARTIFACTS := $(PREFIX_A)libphoenix.a
SBOM_MAKEFILE_PATH := $(CURDIR)/Makefile
LICENSE := BSD-3-Clause AND BSD-2-Clause AND Spencer-94 AND BSD-4-Clause-UC AND LGPL-2.1-or-later
LOCAL_SBOM := sbom.json
ifeq ($(LIBM_USE_LIBMCS),y)
  LICENSE += AND SunPro AND MIT AND LicenseRef-RedHat-newlib AND LicenseRef-Public-Domain
  LOCAL_SBOM += libm/sbom-libmcs.json
else
  LOCAL_SBOM += libm/sbom-libmcs-headers.json
endif
ifeq ($(TARGET_SUFF),aarch64)
  LICENSE += AND MIT
  LOCAL_SBOM += arch/aarch64/sbom.json
endif
include $(MAKES_PATH)/generate-sbom.mk
all: $(SBOM_FRAG)

$(OBJS): $(LIBM_FEATURE_CONFIG)

# incremental build fix
LIBPHOENIX_DEP_FILES := $(OBJS:.o=.c.d) $(OBJS:.o=.S.d)
LIBPHOENIX_DEP_FILES += $(CRT0_OBJS:.o=.c.d) $(CRT0_OBJS:.o=.S.d)
-include $(LIBPHOENIX_DEP_FILES)

$(PREFIX_A)libphoenix.a: $(OBJS)
	$(ARCH)

$(PREFIX_A)crt0.o: $(CRT0_OBJS)
	$(ARCH)


SRCHEADERS := $(shell find include -name \*.h)

install: install-headers install-libs

install-headers: $(SRCHEADERS) $(LIBM_FEATURE_CONFIG)
	@echo INSTALL "$(HEADERS_INSTALL_DIR)/*"; \
	mkdir -p "$(HEADERS_INSTALL_DIR)"; \
	cp -a include/* "$(HEADERS_INSTALL_DIR)"; \
	cp -a libm/include/* "$(HEADERS_INSTALL_DIR)"; \
	cp -a "$(LIBM_FEATURE_CONFIG)" "$(HEADERS_INSTALL_DIR)";

# TODO: remove `rm crt0.o` when we will be sure it's not a symlink to libphoenix.a anymore
install-libs: $(LIB_TARGETS)
	@echo INSTALL "$(LIBC_INSTALL_DIR)/*"; \
	mkdir -p "$(LIBC_INSTALL_DIR)"; \
	rm -rf "$(LIBC_INSTALL_DIR)/crt0.o"; \
	cp -a $^ "$(LIBC_INSTALL_DIR)"; \
	(cd $(LIBC_INSTALL_DIR) && \
		for lib in $(LIBC_INSTALL_NAMES); do \
			if [ ! -e "$$lib" ]; then \
				ln -sf "libphoenix.a" "$$lib"; \
			fi \
	done)

.PHONY: clean all install install-headers install-libs FORCE
clean:
	@echo "rm -rf $(BUILD_DIR)"

ifneq ($(filter clean,$(MAKECMDGOALS)),)
	$(shell rm -rf $(BUILD_DIR))
	$(shell rm -f string/*.inc)
endif
