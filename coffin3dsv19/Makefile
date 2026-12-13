#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------
ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

TARGET      := $(notdir $(CURDIR))
BUILD       := build
SOURCES     := source
DATA        := data
INCLUDES    := source

# Lo que se ve en el menu HOME / Homebrew Launcher: titulo (nombre completo del juego), descripcion y autor
APP_TITLE       := The Coffin of Andy and Leyley
APP_DESCRIPTION := The Coffin of Andy and Leyley
APP_AUTHOR      := SilverSkull777

# Herramientas para el .cia (makerom y bannertool). Se buscan primero en la carpeta tools/ y si no en el PATH.
MAKEROM    ?= $(firstword $(wildcard $(CURDIR)/tools/makerom.exe $(CURDIR)/tools/makerom) makerom)
BANNERTOOL ?= $(firstword $(wildcard $(CURDIR)/tools/bannertool.exe $(CURDIR)/tools/bannertool) bannertool)

# Variantes EXPERIMENTALES del .cia (haz 'make clean' al cambiar). Por defecto (PERF=0) va la configuracion de siempre,
# que no crashea el HOME Menu:
#   make PERF=1 : prioridad 48 + tiempo de CPU en el nucleo 1 (hacia crashear el HOME Menu en la consola del usuario)
#   make PERF=2 : como PERF=0 pero dejando que el proceso use tambien el nucleo 1 (AffinityMask 3). Prueba con esta primero.
# Mira en log.txt las lineas "AUDIO: hilo en el nucleo 1" y "RENDIMIENTO: ... fps" para comparar .cia y .3dsx.
PERF ?= 0
ifeq ($(PERF),1)
PERFFLAGS := -DCIA_PERF
else
PERFFLAGS :=
endif
ifeq ($(PERF),0)
RSF_FILE  := meta/app.rsf
else
RSF_FILE  := $(CURDIR)/$(BUILD)/app.rsf
endif

ARCH    := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

CFLAGS  := -g -Wall -O2 -mword-relocations -fomit-frame-pointer -ffunction-sections \
           $(ARCH) $(INCLUDE) -D__3DS__ $(PERFFLAGS)
CXXFLAGS:= $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++11
ASFLAGS := -g $(ARCH)
LDFLAGS  = -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS    := -lopusfile -lopus -logg -lcitro2d -lcitro3d -lctru -lm
LIBDIRS := $(PORTLIBS) $(CTRULIB)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT := $(CURDIR)/$(TARGET)
export TOPDIR := $(CURDIR)
export VPATH  := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) $(foreach dir,$(DATA),$(CURDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
export LD      := $(CC)
export OFILES  := $(CFILES:.c=.o)
export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) $(foreach dir,$(LIBDIRS),-I$(dir)/include) -I$(CURDIR)/$(BUILD) -I$(PORTLIBS)/include/opus
export LIBPATHS:= $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

export APP_ICON := $(firstword $(wildcard $(CURDIR)/meta/icon.png) $(DEVKITPRO)/libctru/default_icon.png)

.PHONY: $(BUILD) clean all cia
all: $(BUILD) cia

$(BUILD):
	@mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

# .cia instalable con FBI. Si faltan makerom o bannertool solo avisa: el .3dsx ya esta hecho.
cia: $(BUILD)
	@if [ "$(PERF)" = "1" ]; then sed 's/Priority                : 16/Priority                : 48/' meta/app.rsf > $(BUILD)/app.rsf; fi
	@if [ "$(PERF)" = "2" ]; then sed 's/^\([[:space:]]*AffinityMask[[:space:]]*:[[:space:]]*\)1\([[:space:]]*\)$$/\13\2/' meta/app.rsf > $(BUILD)/app.rsf; fi
	@if ! command -v "$(MAKEROM)" >/dev/null 2>&1 || ! command -v "$(BANNERTOOL)" >/dev/null 2>&1; then \
		echo "AVISO: no se genero el .cia (faltan makerom y/o bannertool, mira LEEME.txt). El .3dsx si esta listo."; \
	else \
		"$(BANNERTOOL)" makebanner -i meta/banner.png -a meta/audio.wav -o $(BUILD)/banner.bnr && \
		"$(BANNERTOOL)" makesmdh -s "$(APP_TITLE)" -l "$(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i meta/icon.png -o $(BUILD)/icon.icn && \
		"$(MAKEROM)" -f cia -o $(TARGET).cia -elf $(TARGET).elf -rsf $(RSF_FILE) -icon $(BUILD)/icon.icn -banner $(BUILD)/banner.bnr -exefslogo -target t && \
		echo "built ... $(TARGET).cia"; \
	fi

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).3dsx $(OUTPUT).smdh $(TARGET).elf $(TARGET).cia

else
.PHONY: all
DEPENDS := $(OFILES:.o=.d)

all: $(OUTPUT).3dsx

# regenera el .smdh (nombre/autor del .3dsx) cuando cambia el Makefile
$(OUTPUT).smdh: $(TOPDIR)/Makefile

$(OUTPUT).3dsx: $(OUTPUT).elf $(OUTPUT).smdh
$(OUTPUT).elf: $(OFILES)

-include $(DEPENDS)
endif
