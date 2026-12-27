#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules
include $(TOPDIR)/../common/version.mk

TARGET ?= pctc-sysmodule
BUILD ?= build
SOURCES := \
	source \
	. \
	../common/crypto \
	../common/update \
	../common/protocol \
	../common/rules \
	../common/security \
	../common/time \
	../common/token \
	../common/usage \
	../common/notification \
	../third_party/cjson \
	../platform \
	../platform/switch
DATA :=
MANIFEST_INCLUDE ?= ../build/generated
INCLUDES := . .. ../common ../common/crypto ../platform ../platform/switch $(MANIFEST_INCLUDE)
CONFIG_JSON ?= sysmodule.json
NO_ICON := 1
NO_NACP := 1

ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS := -std=gnu99 -g -Os -Wall -Wextra -Werror -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-unwind-tables $(ARCH) $(DEFINES)
CFLAGS += $(INCLUDE) -D__SWITCH__
ASFLAGS := -g $(ARCH)
LDFLAGS = -specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map),--gc-sections,-u,PLAYWISE_EMBEDDED_MANIFEST
LIBS := -lnx
LIBDIRS := $(PORTLIBS) $(LIBNX)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT := $(CURDIR)/$(TARGET)
export TOPDIR := $(CURDIR)
export VPATH := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) $(foreach dir,$(DATA),$(CURDIR)/$(dir))
export VPATH := $(VPATH) $(CURDIR)/../companion
export DEPSDIR := $(CURDIR)/$(BUILD)

SYSMODULE_CFILES := \
	input_owner.c \
	notification_preferences.c \
	notification_text.c \
	reason_notification.c \
	sysmodule_reason.c \
	update_install.c \
	ipc_server.c \
	lab_session.c \
	lab_session_report.c \
	lab_selfdrive.c \
	sysmodule_storage.c \
	sysmodule_audit.c \
	usage_evidence.c \
	sysmodule_history.c \
	sysmodule_results.c \
	sysmodule_control.c \
	sysmodule_setup.c \
	sysmodule_requests.c \
	sysmodule_calendar.c \
	sysmodule_config_backup.c \
	sysmodule_request_grants.c \
	sysmodule_request_recovery.c \
	sysmodule_dock.c \
	sysmodule_passcodes.c \
	sysmodule_core.c
CFILES := $(foreach dir,$(filter-out .,$(SOURCES)),$(notdir $(wildcard $(dir)/*.c))) $(SYSMODULE_CFILES) $(EXTRA_CFILES)
SFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES := $(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

export LD := $(CC)
export OFILES_BIN := $(addsuffix .o,$(BINFILES))
export OFILES_SRC := $(CFILES:.c=.o) $(SFILES:.s=.o)
export OFILES := $(OFILES_BIN) $(OFILES_SRC)
export HFILES_BIN := $(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
	$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
	-I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)
export APP_JSON := $(TOPDIR)/$(CONFIG_JSON)

.PHONY: all clean $(BUILD)

all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).nsp $(TARGET).nso $(TARGET).npdm $(TARGET).elf

else

.PHONY: all

DEPENDS := $(OFILES:.o=.d)

all: $(OUTPUT).nsp
# Generated .d files track the units that actually embed the manifest.
$(OFILES): $(TOPDIR)/Makefile $(TOPDIR)/../common/version.mk

$(OUTPUT).nsp: $(OUTPUT).nso $(OUTPUT).npdm

$(OUTPUT).nso: $(OUTPUT).elf

$(OUTPUT).elf: $(OFILES)

$(OFILES_SRC): $(HFILES_BIN)

%.bin.o	%_bin.h : %.bin
	@echo $(notdir $<)
	@$(bin2o)

-include $(DEPENDS)

endif
