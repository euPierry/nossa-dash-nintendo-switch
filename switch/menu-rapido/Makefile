# O menu rapido (exefs.nsp para atmosphere/contents/010000000000100C). Precisa do devkitPro.
export DEVKITPRO ?= /opt/devkitpro
PREFIXO := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
LIBNX := $(DEVKITPRO)/libnx
TOOLS := $(DEVKITPRO)/tools/bin
ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CXXFLAGS := -std=gnu++23 -O2 -g -Wall -Wno-unused-function -ffunction-sections -fdata-sections $(ARCH) -D__SWITCH__ \
	-fno-exceptions -fno-rtti -Iinc -I$(LIBNX)/include

exefs.nsp: menu.cpp desenho.h ventoinha.inc ../ventoinha.h menu-rapido.json
	mkdir -p build/exefs
	$(PREFIXO)g++ $(CXXFLAGS) -specs=$(LIBNX)/switch.specs $(ARCH) -Wl,--gc-sections menu.cpp -L$(LIBNX)/lib -lnx -lm -o build/menu.elf
	$(TOOLS)/elf2nso build/menu.elf build/exefs/main
	$(TOOLS)/npdmtool menu-rapido.json build/exefs/main.npdm
	$(TOOLS)/build_pfs0 build/exefs $@
