.SUFFIXES:

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules
include $(TOPDIR)/../common/version.mk

TARGET := playwise-net
BUILD := build
SOURCES := source . ../common/crypto ../common/protocol ../common/token ../common/rules ../common/usage \
	../common/security ../common/time ../third_party/cjson ../platform ../platform/switch ../companion
INCLUDES := . .. ../build/generated

ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS := -std=gnu99 -g -Os -Wall -Wextra -Werror -Wformat -Wformat-security \
	-ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-unwind-tables $(ARCH) $(INCLUDE) -D__SWITCH__ -DPTC_IPC_CLIENT_NET
LDFLAGS = -specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map),--gc-sections,-u,PLAYWISE_EMBEDDED_MANIFEST
LIBS := -lnx -lm
LIBDIRS := $(LIBNX)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT := $(CURDIR)/$(TARGET)
export TOPDIR := $(CURDIR)
export VPATH := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)
export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
	$(foreach dir,$(LIBDIRS),-I$(dir)/include)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)
export APP_JSON := $(CURDIR)/sysmodule.json
export LD := $(CC)
export OFILES := main.o net_config.o http_parser.o net_recovery.o snapshot_reader.o \
	lan_api.o connection_pool.o remote_auth.o request_schema.o passcode.o error_code.o \
	activity_history.o redemption_history.o daily_summary.o usage_timeline.o sha256.o credential_policy.o rules.o holiday_calendar.o holiday_calendar_import.o calendar_store.o \
	ptc_time.o cJSON.o fs_storage.o time_client.o time_provider.o switch_ipc_client.o

.PHONY: all clean $(BUILD)

all: $(BUILD)

$(BUILD):
	@mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@rm -rf $(BUILD) $(TARGET).nsp $(TARGET).nso $(TARGET).npdm $(TARGET).elf

else

.PHONY: all

all: $(OUTPUT).nsp
$(OFILES): $(TOPDIR)/Makefile $(TOPDIR)/../common/version.mk
$(OUTPUT).nsp: $(OUTPUT).nso $(OUTPUT).npdm
$(OUTPUT).nso: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)

-include $(OFILES:.o=.d)

endif
