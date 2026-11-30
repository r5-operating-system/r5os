# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Host build of AMD Display Core (DCN 2.1) and the R5 display layer, for the
# "Display Core in a box" test on the PC (WSL, gcc). Display Core comes from
# the pinned Linux source (../fetch-dc.sh); nothing of it is in this
# repository. Output goes to $(OUT).

LINUX ?= $(HOME)/src/linux-7.2.11
OUT ?= $(HOME)/r5dc-build
DISP := $(LINUX)/drivers/gpu/drm/amd/display
AMDINC := $(LINUX)/drivers/gpu/drm/amd/include
HERE := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
AMD := $(abspath $(HERE)/..)
LIB := $(abspath $(HERE)/../../lib)

DC_SRCS := $(shell cat $(AMD)/sources-dcn21.txt)
R5_SRCS := $(wildcard $(AMD)/dm/*.c)
LIB_SRCS := $(LIB)/r5_display.c
HOST_SRCS := $(wildcard $(HERE)/*.c)

DC_INCDIRS := dc/inc dc/inc/hw dc/clk_mgr dc/hwss dc/resource dc/dsc dc/optc \
	dc/dpp dc/hubbub dc/dccg dc/hubp dc/dio dc/dwb dc/hpo dc/mmhubbub dc/mpc \
	dc/opp dc/pg dc/soc_and_ip_translator dc/link dc/link/hwss \
	dc/link/protocols dc/link/accessories modules/inc modules/freesync \
	modules/color modules/info_packet modules/power dmub/inc modules/hdcp \
	dc/dml2_0 dc/dml2_0/dml21/src/dml2_core dc/dml2_0/dml21/src/dml2_mcg \
	dc/dml2_0/dml21/src/dml2_dpmm dc/dml2_0/dml21/src/dml2_pmo \
	dc/dml2_0/dml21/src/dml2_standalone_libraries dc/dml2_0/dml21/src/inc \
	dc/dml2_0/dml21/inc dc/dml2_0/dml21

CPPFLAGS := -I$(AMD)/compat/include -I$(LIB) -I$(AMD)/dm \
	-I$(DISP) -I$(DISP)/dc $(addprefix -I$(DISP)/,$(DC_INCDIRS)) \
	-I$(DISP)/include -I$(AMDINC) -I$(AMDINC)/asic_reg -I$(LINUX)/include \
	-I$(LINUX)/drivers/gpu/drm/amd/amdgpu \
	-DLITTLEENDIAN_CPU=1 -DATOM_BIG_ENDIAN=0 -DCONFIG_DRM_AMD_DC_FP=1 -DBUILD_FEATURE_TIMING_SYNC=0 -DR5_DC_HOST=1
CFLAGS := -std=gnu11 -O1 -g -fno-strict-aliasing -fcommon -w -Wno-error

DC_OBJS := $(patsubst %.c,$(OUT)/dc/%.o,$(DC_SRCS))
R5_OBJS := $(patsubst $(AMD)/dm/%.c,$(OUT)/r5/%.o,$(R5_SRCS))
HOST_OBJS := $(patsubst $(HERE)/%.c,$(OUT)/host/%.o,$(HOST_SRCS))
LIB_OBJS := $(OUT)/lib/r5_display.o

all: $(OUT)/dc-in-a-box

$(OUT)/dc/%.o: $(DISP)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@ 2> $@.err || \
		{ echo "FAIL $*"; head -5 $@.err; false; }

$(OUT)/r5/%.o: $(AMD)/dm/%.c $(LIB)/R5Display.h $(AMD)/dm/r5_amd.h
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -std=gnu11 -O1 -g -Wall -c $< -o $@

$(OUT)/lib/%.o: $(LIB)/%.c $(LIB)/R5Display.h
	@mkdir -p $(dir $@)
	$(CC) -I$(LIB) -std=gnu11 -O1 -g -Wall -c $< -o $@

$(OUT)/host/%.o: $(HERE)/%.c $(LIB)/R5Display.h
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -std=gnu11 -O1 -g -Wall -c $< -o $@

$(OUT)/dc-in-a-box: $(DC_OBJS) $(R5_OBJS) $(LIB_OBJS) $(HOST_OBJS)
	$(CC) -o $@ $^ -lm

dc-objs: $(DC_OBJS)

# The names Display Core still needs after R5's files, for
# gen-other-asic-stubs.py
undef: $(DC_OBJS) $(filter-out %r5_dc_other_asics.o,$(R5_OBJS)) $(LIB_OBJS)
	ld -r -o $(OUT)/all.o $^
	nm -u $(OUT)/all.o | awk '{print $$2}' | sort > $(OUT)/undef.txt
	wc -l < $(OUT)/undef.txt

clean:
	rm -rf $(OUT)

.PHONY: all clean dc-objs undef
