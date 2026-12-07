#---------------------------------------------------------------------------------
# Cover Flow Pro - PSL1GHT / Tiny3D build.
# Structure mirrors wargio/tiny3D samples/sprites2D/Makefile (standard PSL1GHT
# template). Package variables are set BEFORE including ppu_rules because
# ppu_rules assigns them with ?= defaults.
#   make        -> coverflowpro.self / .elf
#   make pkg    -> coverflowpro.pkg (+ coverflowpro.gnpdrm.pkg)
#---------------------------------------------------------------------------------
.SUFFIXES:
ifeq ($(strip $(PSL1GHT)),)
$(error "Please set PSL1GHT in your environment. export PSL1GHT=<path>")
endif

TITLE     := Cover Flow Pro
APPID     := SPKF00001
CONTENTID := UP0001-$(APPID)_00-0000000000000000
ICON0     := $(CURDIR)/pkgfiles/ICON0.PNG
SFOXML    := $(CURDIR)/sfo.xml

include $(PSL1GHT)/ppu_rules

#---------------------------------------------------------------------------------
TARGET   := coverflowpro
BUILD    := build
SOURCES  := src/core src/ps3
DATA     :=
INCLUDES := src/core src/ps3
PKGFILES := $(CURDIR)/pkgfiles

SCETOOL_FLAGS +=

#---------------------------------------------------------------------------------
# libraries: same set as the Tiny3D sprites2D sample, plus libsysfs for
# sysFsOpendir/Readdir/Stat (Apollo Save Tool links it the same way).
# 1.6.8: tiny3d_cfp = the installed libtiny3d.a with its vertex-buffer position
# made visible (objcopy --globalize-symbol, code unchanged), so the app can
# give each frame its own half of the buffer: render_tiny3d.c, ps3_render_after_flip.
T3D_GLOBALS := pos_rsx_vertex off_start_vertex size_rsx_vertex
LIBS := -ltiny3d_cfp -lrsx -lsimdmath -lgcm_sys -lio -lsysutil -laudio -lnet -lrt -lsysfs -llv2 -lpngdec -ljpgdec -lsysmodule -lm

CFLAGS   = -O2 -Wall -std=gnu99 -mcpu=cell $(MACHDEP) $(INCLUDE)

# 0.9.3: HTTPS (Download Missing Covers) with mbedTLS, built by ci/build_ps3.sh
# into portlibs as libsfmbedtls.a. make SF_TLS=1 to use it.
SF_TLS ?= 0
ifeq ($(SF_TLS),1)
LIBS     := -lsfmbedtls $(LIBS)
CFLAGS   += -DSF_HAVE_TLS -DMBEDTLS_CONFIG_FILE='"sf_mbedtls_config.h"'
endif
CXXFLAGS = $(CFLAGS)
LDFLAGS  = $(MACHDEP) -Wl,-Map,$(notdir $@).map -Wl,--wrap=videoConfigure -Wl,--wrap=gcmInitBody   # 1.6.2 / 1.6.8: main.c __wrap_*

LIBDIRS :=

#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT   := $(CURDIR)/$(TARGET)
export VPATH    := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
                   $(foreach dir,$(DATA),$(CURDIR)/$(dir))
export DEPSDIR  := $(CURDIR)/$(BUILD)
export BUILDDIR := $(CURDIR)/$(BUILD)

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
sFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
SFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.S)))
BINFILES := $(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

ifeq ($(strip $(CPPFILES)),)
export LD := $(CC)
else
export LD := $(CXX)
endif

export OFILES := $(addsuffix .o,$(BINFILES)) \
                 $(CPPFILES:.cpp=.o) $(CFILES:.c=.o) \
                 $(sFILES:.s=.o) $(SFILES:.S=.o)

export INCLUDE := $(foreach dir,$(INCLUDES), -I$(CURDIR)/$(dir)) \
                  $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                  $(LIBPSL1GHT_INC) \
                  -I$(CURDIR)/$(BUILD) -I$(PORTLIBS)/include

export LIBPATHS := -L$(BUILDDIR) $(foreach dir,$(LIBDIRS),-L$(dir)/lib) \
                   $(LIBPSL1GHT_LIB) -L$(PORTLIBS)/lib

.PHONY: $(BUILD) clean pkg run

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT).fake.self $(OUTPUT)*.pkg

run:
	ps3load $(OUTPUT).self

pkg: $(BUILD) $(OUTPUT).pkg

#---------------------------------------------------------------------------------
else

DEPENDS := $(OFILES:.o=.d)

$(OUTPUT).self: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES) | libtiny3d_cfp.a

libtiny3d_cfp.a: $(PORTLIBS)/lib/libtiny3d.a
	@echo $(notdir $@)
	@$(OBJCOPY) $(foreach s,$(T3D_GLOBALS),--globalize-symbol=$(s)) $< $@

-include $(DEPENDS)

endif
#---------------------------------------------------------------------------------
