#---------------------------------------------------------------------------------
# Switch homebrew launcher (.nro) for the MonoGame games in this repo.
#
# Links the mono runtime from mono-nx (interpreter mode) with SDL2, Mesa OpenGL and
# OpenAL Soft from devkitPro's portlibs, plus the shims MonoGame needs.
# Use ../build.sh rather than running make by hand: it sets the variables below
# and runs this inside devkitPro's Docker image.
#
# Required:
#   DEVKITPRO        - set by the devkitpro/devkita64 image
#   MONO_NX          - a mono-nx checkout with its prebuilt SDK unpacked in it (dotnet_runtime/, icu/)
#   TARGET           - output name, e.g. HelloSwitch
#   LAUNCH_ASSEMBLY  - managed entry assembly next to the .nro, e.g. HelloSwitch.dll
# Optional:
#   APP_TITLE, APP_AUTHOR, APP_VERSION, ICON
#---------------------------------------------------------------------------------
.SUFFIXES:

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif
ifneq ($(MAKECMDGOALS),clean)
ifeq ($(strip $(MONO_NX)),)
$(error "Please set MONO_NX to a mono-nx checkout with its SDK unpacked")
endif
ifeq ($(strip $(TARGET)),)
$(error "Please set TARGET")
endif
ifeq ($(strip $(LAUNCH_ASSEMBLY)),)
$(error "Please set LAUNCH_ASSEMBLY")
endif
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

MONO_NX_ROOT		:= $(MONO_NX)/dotnet_runtime
ICU_NX_INSTALL_DIR	:= $(MONO_NX)/icu/libnx
MONO_NX_SHARED		:= $(MONO_NX)/native/shared
MONO_LIB			:= $(MONO_NX_ROOT)/artifacts/obj/mono/libnx.arm64.Debug
NATIVE_LIB			:= $(MONO_NX_ROOT)/artifacts/bin/native/net9.0-libnx-Debug-arm64

BUILD		:=	build/$(TARGET)
APP_TITLE	?=	$(TARGET)
APP_AUTHOR	?=	Peggle Enhanced
APP_VERSION	?=	0.1

# Our own sources come first so source/dl_shim.c replaces mono-nx's copy.
SOURCE_DIRS	:=	$(CURDIR)/source \
				$(MONO_NX_SHARED) \
				$(MONO_NX_SHARED)/third_party/ini

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE

CFLAGS	:=	-g -Wall -O2 -ffunction-sections $(ARCH) $(DEFINES)

CFLAGS	+=	$(INCLUDE) -D__SWITCH__ \
			-I$(MONO_NX_ROOT)/artifacts/bin/mono/libnx.arm64.Debug/include/mono-2.0 \
			-I$(ICU_NX_INSTALL_DIR)/include \
			-DU_DISABLE_RENAMING=1 \
			-DLAUNCH_ASSEMBLY=\"$(LAUNCH_ASSEMBLY)\" \
			-DAPP_FOLDER=\"$(TARGET)\"

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions -std=c++17

ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map) \
			-Wl,--wrap=fopen # line-buffered log, see source/main.c

LIBS	:=  \
			$(NATIVE_LIB)/libSystem.IO.Compression.Native.a \
			$(NATIVE_LIB)/libSystem.Globalization.Native.a \
			$(NATIVE_LIB)/libSystem.Native.a \
			$(ICU_NX_INSTALL_DIR)/lib/libicui18n.a \
			$(ICU_NX_INSTALL_DIR)/lib/libicuuc.a \
			$(ICU_NX_INSTALL_DIR)/lib/libicudata.a \
			$(MONO_LIB)/out/lib/libmonosgen-2.0.a \
			$(MONO_LIB)/out/lib/libmono-component-debugger-static.a \
			$(MONO_LIB)/out/lib/libmono-component-diagnostics_tracing-stub-static.a \
			$(MONO_LIB)/out/lib/libmono-component-hot_reload-stub-static.a \
			$(MONO_LIB)/out/lib/libmono-component-marshal-ilgen-static.a \
			$(MONO_LIB)/_deps/fetchzlibng-build/libz.a \
			-pthread \
			`$(PREFIX)pkg-config --libs sdl2 openal` \
			-lnx -lm -lstdc++

LIBDIRS	:= $(PORTLIBS) $(LIBNX)

#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(subst $(TOPDIR)/,,$(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/out/$(TARGET)/$(TARGET)
export TOPDIR	:=	$(CURDIR)
export VPATH	:=	$(SOURCE_DIRS)
export DEPSDIR	:=	$(CURDIR)/$(BUILD)

# sort also drops the duplicate dl_shim.c; VPATH finds ours first.
CFILES		:=	$(sort $(foreach dir,$(SOURCE_DIRS),$(notdir $(wildcard $(dir)/*.c))))
export LD	:=	$(CC)

export OFILES	:=	$(CFILES:.c=.o)

export INCLUDE	:=	-I$(CURDIR)/source -I$(MONO_NX_SHARED) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ifeq ($(strip $(ICON)),)
	export APP_ICON := $(LIBNX)/default_icon.jpg
else
	export APP_ICON := $(abspath $(ICON))
endif

export NROFLAGS += --icon=$(APP_ICON) --nacp=$(CURDIR)/$(BUILD)/$(TARGET).nacp
export APP_TITLE APP_AUTHOR APP_VERSION

.PHONY: $(BUILD) clean all

all: $(BUILD)

$(BUILD):
	@mkdir -p $@ out/$(TARGET)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@rm -fr build out

#---------------------------------------------------------------------------------
else
.PHONY:	all

DEPENDS	:=	$(OFILES:.o=.d)

all	:	$(OUTPUT).nro

$(OUTPUT).nro	:	$(OUTPUT).elf $(CURDIR)/$(TARGET).nacp

$(CURDIR)/$(TARGET).nacp : $(OUTPUT).elf

$(OUTPUT).elf	:	$(OFILES)

-include $(DEPENDS)

#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------
