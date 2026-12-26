# GL-C-011P custom firmware. The sorted file list keeps the link order, and so the image, reproducible.
# Build in WSL (Ubuntu-24.04):  make -j
# Toolchain: /opt/tc32 (Telink tc32 gcc 4.5.1). SDK: ../toolchain/sdk (Telink Zigbee SDK v3.7.2.0)

PROJECT  ?= gl_c_011p_2cct
TC32     ?= /opt/tc32/bin/
SDK      ?= ../toolchain/sdk
SRC      := src
OUT      := build
PYTHON   ?= python3

DEFS := -DMCU_CORE_8258=1 -DMCU_STARTUP_8258=1 -DROUTER=1 -D__PROJECT_TL_DIMMABLE_LIGHT__=1 $(EXTRA_DEFS)
ifdef APP_BUILD
DEFS += -DAPP_BUILD=$(APP_BUILD)
endif
ifdef OTA_TEST_BROKEN
DEFS += -DOTA_TEST_BROKEN=1
endif

CFLAGS := -O2 -ffunction-sections -fdata-sections -Wall -fpack-struct -fshort-enums \
  -finline-small-functions -std=gnu99 -funsigned-char -fshort-wchar -fms-extensions \
  -nostartfiles -nostdlib $(DEFS)

INC := -I$(SRC) -I$(SDK)/platform -I$(SDK)/platform/chip_8258 -I$(SDK)/proj -I$(SDK)/proj/common \
  -I$(SDK)/zigbee/af -I$(SDK)/zigbee/include -I$(SDK)/zigbee/bdb/includes \
  -I$(SDK)/zigbee/common/includes -I$(SDK)/zigbee/ota -I$(SDK)/zigbee/zbapi -I$(SDK)/zigbee/zcl \
  -I$(SDK)/zigbee/zdo -I$(SDK)/zigbee/gp -I$(SDK)/zigbee/wwah -I$(SDK)/zbhci

LDSCRIPT := boot_gl_c_011p.link
LIBDIRS  := -L$(SDK)/platform/lib -L$(SDK)/zigbee/lib/tc32 -L$(SDK)/platform/tc32
LIBS     := -lzb_router -ldrivers_8258 -lsoft-fp -lfirmware_encrypt

APP_C  := $(wildcard $(SRC)/*.c)
SDK_C  := $(wildcard $(SDK)/proj/common/*.c) $(wildcard $(SDK)/proj/os/*.c) \
          $(filter-out %/drv_usb.c,$(wildcard $(SDK)/proj/drivers/*.c)) \
          $(shell find $(SDK)/zigbee -name '*.c' | LC_ALL=C sort -f) \
          $(SDK)/platform/services/b85m/irq_handler.c \
          $(wildcard $(SDK)/platform/chip_8258/*.c) $(wildcard $(SDK)/platform/chip_8258/flash/*.c)
SDK_S  := $(SDK)/platform/boot/8258/cstartup_8258.S $(SDK)/platform/boot/link_cfg.S $(SDK)/platform/tc32/div_mod.S

OBJS := $(patsubst $(SRC)/%.c,$(OUT)/app/%.o,$(APP_C)) \
        $(patsubst $(SDK)/%.c,$(OUT)/sdk/%.o,$(SDK_C)) \
        $(patsubst $(SDK)/%.S,$(OUT)/sdk/%.o,$(SDK_S))

ELF := $(OUT)/$(PROJECT).elf
BIN := $(OUT)/$(PROJECT).bin

all: $(BIN)

$(OUT)/app/%.o: $(SRC)/%.c
	@mkdir -p $(dir $@)
	@echo CC $<
	@$(TC32)tc32-elf-gcc $(CFLAGS) $(INC) -c -o $@ $<

$(OUT)/sdk/%.o: $(SDK)/%.c
	@mkdir -p $(dir $@)
	@$(TC32)tc32-elf-gcc $(CFLAGS) $(INC) -c -o $@ $<

$(OUT)/sdk/%.o: $(SDK)/%.S
	@mkdir -p $(dir $@)
	@$(TC32)tc32-elf-gcc $(CFLAGS) $(INC) -c -o $@ $<

$(ELF): $(OBJS)
	@echo LD $@
	@$(TC32)tc32-elf-ld --gc-sections -nostartfiles --wrap=efuse_sys_check --wrap=flash_vdd_f_calib $(LIBDIRS) -T$(LDSCRIPT) -o $@ --start-group $(OBJS) $(LIBS) --end-group

$(BIN): $(ELF)
	@$(TC32)tc32-elf-objcopy -O binary $< $@
	@$(SDK)/tools/tl_check_fw2.out $@ >/dev/null   # pad to 16, append CRC32, set size at 0x18 (needed for OTA)
	@$(TC32)tc32-elf-size $<
	@ls -l $@

clean:
	rm -rf $(OUT)

.PHONY: all clean
