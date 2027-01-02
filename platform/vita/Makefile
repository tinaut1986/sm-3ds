# The PS Vita build (platform/vita/README.md). From this folder, on Linux or WSL with VitaSDK:
#   make -j4 [DEBUG_TOOLS=1] [VERSION=1.0.15-dev.3] [CHANNEL=beta|release]   -> build/sm-vita.vpk
# The code is the 3DS's (source/, sm/) over the small libctru layer in include/3ds.h; what is the Vita's own is in
# source/ here and replaces the 3DS files of EXCLUDE.
ROOT := ../..
VITASDK ?= $(HOME)/vitasdk
CC := $(VITASDK)/bin/arm-vita-eabi-gcc
# Objects outside the repository when it is on a slow mount: make BUILD=~/sm-vita-build
BUILD ?= build
DEBUG_TOOLS ?= 0
CHANNEL ?=
VERSION ?= $(shell $(MAKE) -s --no-print-directory -C $(ROOT) print-version 2>/dev/null)

TITLE := Super Metroid
TITLE_ID := SMTV00001

# The 3DS's own: the GPU backend, the installers, the DSP firmware, the FTP server.
EXCLUDE := gpu_ppu_3ds cia_install hb_install dsp_firm dsp_firm_ui ftp_server net_service
SRCS := $(filter-out $(EXCLUDE:%=$(ROOT)/source/%.c),$(wildcard $(ROOT)/source/*.c)) \
	$(filter-out $(ROOT)/sm/src/main.c $(ROOT)/sm/src/opengl.c,$(wildcard $(ROOT)/sm/src/*.c)) \
	$(wildcard $(ROOT)/sm/src/snes/*.c) \
	$(wildcard $(ROOT)/third_party/rcheevos/src/*.c $(ROOT)/third_party/rcheevos/src/rapi/*.c \
	  $(ROOT)/third_party/rcheevos/src/rcheevos/*.c) $(ROOT)/third_party/rcheevos/src/rhash/md5.c \
	$(wildcard source/*.c pkg/*.c)
OBJS := $(patsubst %.c,$(BUILD)/%.o,$(subst $(ROOT)/,root/,$(SRCS)))

ARCH := -march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=hard
INCLUDES := -Iinclude -Isource -I$(BUILD) -I$(ROOT)/source -I$(ROOT)/third_party/sdl_keys -I$(ROOT)/sm -I$(ROOT)/sm/src \
	-I$(ROOT)/third_party/rcheevos/include -I$(ROOT)/third_party/rcheevos/src -I$(ROOT)/third_party/rcheevos/src/rhash
# No automatic NEON: the game reads 16-bit words at odd addresses of its RAM (struct pointers such as the cinematic
# sprites'), and the vector loads GCC makes of those loops need an aligned address and crash.
CFLAGS := $(ARCH) -std=gnu99 -O3 -fno-tree-vectorize -ffast-math -g1 -Wall -fno-strict-aliasing -ffunction-sections -fdata-sections \
	-DFULL_NATIVE -DSYSTEM_VOLUME_MIXER_AVAILABLE=1 -DRC_DISABLE_LUA $(INCLUDES)
LIBS := -lcurl -lssl -lcrypto -lz -lzstd -lpthread -lm \
	-lSceGxm_stub -lSceDisplay_stub -lSceCtrl_stub -lSceTouch_stub -lSceAudio_stub -lSceAppMgr_stub -lSceAppUtil_stub \
	-lSceCommonDialog_stub -lSceIme_stub -lSceSysmodule_stub -lScePower_stub -lSceProcessmgr_stub -lSceIofilemgr_stub \
	-lSceKernelThreadMgr_stub -lSceKernelModulemgr_stub -lSceLibKernel_stub -lSceSysmem_stub -lSceRtc_stub \
	-lSceNet_stub -lSceNetCtl_stub -lSceShaccCg_stub_weak -lScePromoterUtil_stub

.PHONY: all clean FORCE
.DELETE_ON_ERROR:
all: $(BUILD)/sm-vita.vpk

$(BUILD)/root/%.o: $(ROOT)/%.c | $(BUILD)/version.h $(BUILD)/build_config.h
	@mkdir -p $(dir $@)
	@echo $<
	@$(CC) $(CFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/pkg/%.o: pkg/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/source/%.o: source/%.c | $(BUILD)/version.h $(BUILD)/build_config.h
	@mkdir -p $(dir $@)
	@echo $<
	@$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# Written again only when they change, so that they do not rebuild everything.
$(BUILD)/version.h: FORCE
	@mkdir -p $(BUILD)
	@{ echo '#define APP_TITLE "$(TITLE)"'; echo '#define APP_AUTHOR "Tinaut1986"'; echo '#define APP_VERSION "$(VERSION)"'; \
	   echo '#define APP_IS_BETA $(if $(filter beta,$(CHANNEL)),1,0)'; \
	   echo '#define APP_VERSION_LABEL "$(VERSION)$(if $(filter beta,$(CHANNEL)), BETA)"'; } > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
$(BUILD)/build_config.h: FORCE
	@mkdir -p $(BUILD)
	@echo '#define DEBUG_TOOLS $(DEBUG_TOOLS)' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@

$(BUILD)/sm-vita.elf: $(OBJS)
	@echo linking $@
	@$(CC) $(ARCH) -g1 -Wl,-q -Wl,--gc-sections -o $@ $(OBJS) $(LIBS)
$(BUILD)/eboot.bin: $(BUILD)/sm-vita.elf
	@$(VITASDK)/bin/vita-elf-create $< $(BUILD)/sm-vita.velf > /dev/null
	@$(VITASDK)/bin/vita-make-fself -s -c $(BUILD)/sm-vita.velf $@ > /dev/null
$(BUILD)/param.sfo: Makefile
	@$(VITASDK)/bin/vita-mksfoex -s TITLE_ID=$(TITLE_ID) -d PARENTAL_LEVEL=1 -d ATTRIBUTE2=12 "$(TITLE)" $@

# The updater's helper (helper/main.c): a small app that installs the new version while the game is closed.
HELPER_ID := SMTU00001
HELPER_LIBS := -lvita2d -lSceDisplay_stub -lSceGxm_stub -lScePgf_stub -lScePvf_stub -lSceCommonDialog_stub -lSceLibKernel_stub \
	-lSceKernelThreadMgr_stub -lSceProcessmgr_stub -lSceIofilemgr_stub -lSceSysmodule_stub -lSceAppMgr_stub \
	-lScePromoterUtil_stub -lSceAppUtil_stub -lfreetype -lpng -lbz2 -lz -lm -lc
$(BUILD)/helper/eboot.bin: helper/main.c $(wildcard pkg/*)
	@mkdir -p $(dir $@)
	@echo "linking the updater's helper"
	@$(CC) $(ARCH) -O2 -Wall -Wl,-q -Ipkg -o $(BUILD)/helper/helper.elf helper/main.c pkg/pkg.c pkg/sha1.c $(HELPER_LIBS)
	@$(VITASDK)/bin/vita-elf-create $(BUILD)/helper/helper.elf $(BUILD)/helper/helper.velf > /dev/null
	@$(VITASDK)/bin/vita-make-fself -s -c $(BUILD)/helper/helper.velf $@ > /dev/null
$(BUILD)/helper/param.sfo: Makefile
	@mkdir -p $(dir $@)
	@$(VITASDK)/bin/vita-mksfoex -s TITLE_ID=$(HELPER_ID) -s APP_VER=01.00 "$(TITLE) Updater" $@

ASSETS := $(wildcard sce_sys/*.png sce_sys/livearea/contents/* shaders/*.gxp)
ROMFS := $(shell find $(ROOT)/romfs -type f ! -name '*.smc' ! -name '*.sfc' ! -name '*.SMC' ! -name '*.SFC')
$(BUILD)/sm-vita.vpk: $(BUILD)/eboot.bin $(BUILD)/param.sfo $(ASSETS) $(ROMFS) $(BUILD)/helper/eboot.bin $(BUILD)/helper/param.sfo
	@$(VITASDK)/bin/vita-pack-vpk -s $(BUILD)/param.sfo -b $(BUILD)/eboot.bin $(foreach f,$(ASSETS),-a $(f)=$(f)) \
	  $(foreach f,$(ROMFS),-a $(f)=$(f:$(ROOT)/%=%)) \
	  -a $(BUILD)/helper/eboot.bin=helper/eboot.bin -a $(BUILD)/helper/param.sfo=helper/param.sfo $@ > /dev/null
	@echo "built $@"

clean:
	rm -rf $(BUILD)
-include $(OBJS:.o=.d)
