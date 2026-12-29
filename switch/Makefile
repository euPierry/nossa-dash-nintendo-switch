# Gera nossa-dash.nro, que abre como homebrew, e menu.nsp, que entra no lugar do menu HOME: é a mesma dash. Precisa do devkitPro (switch-dev, deko3d e uam).
ifeq ($(strip $(DEVKITPRO)),)
$(error Defina DEVKITPRO com a pasta do devkitPro)
endif
include $(DEVKITPRO)/libnx/switch_rules
# a instalação do Linux traz as ferramentas nestas duas pastas
export PATH := $(DEVKITPRO)/tools/bin:$(DEVKITPRO)/devkitA64/bin:$(PATH)

DASH     := ../nossa-dash
BUILD    := build
VERSAO   ?= 0.0
FONTES   := $(addprefix $(DASH)/,main.c ui.c covers.c looks.c work.c community.c update.c tls.c ftp.c pipe.c ports.c package.c) comum.c ausente.c sistema_switch.c casa_switch.c cheio_switch.c instala_switch.c gestor_switch.c saves_switch.c perfis_switch.c ensaio.c rede.c tela_switch.c
OBJETOS  := $(addprefix $(BUILD)/,$(notdir $(FONTES:.c=.o)))
VPATH    := $(DASH) . abridor

ARCH     := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS   := -std=gnu23 -O2 -g -Wall -Wextra -Wframe-larger-than=60000 -Wno-unused-function -Wno-format-truncation -ffunction-sections -fdata-sections $(ARCH) -I$(DEVKITPRO)/portlibs/switch/include \
            -D__SWITCH__ -D_GNU_SOURCE= -DNOSSA_SWITCH -DNOSSA_VERSAO='"$(VERSAO)"' -include caminho.h -Iinc -I. -I$(DASH) -I$(LIBNX)/include -I$(DEVKITPRO)/portlibs/switch/include --embed-dir=$(BUILD) --embed-dir=$(DASH)
LDFLAGS  := -specs=$(LIBNX)/switch.specs -g $(ARCH) -Wl,--gc-sections -L$(LIBNX)/lib -L$(DEVKITPRO)/portlibs/switch/lib
LIBS     := -lzstd -lmbedtls -lmbedx509 -lmbedcrypto -lz -ldeko3dd -lnx -lm

all: nossa-dash.nro menu.nsp

nossa-dash.nro: $(BUILD)/nossa-dash.elf $(BUILD)/nossa-dash.nacp
	elf2nro $< $@ --icon=$(LIBNX)/default_icon.jpg --nacp=$(BUILD)/nossa-dash.nacp

$(BUILD)/nossa-dash.nacp: Makefile | $(BUILD)
	nacptool --create "Nossa Dash" "Nossa Dash" "$(VERSAO)" $@

$(BUILD)/nossa-dash.elf: $(OBJETOS)
	$(CC) $(LDFLAGS) $^ $(LIBS) -o $@

$(BUILD)/menu.elf: $(OBJETOS) $(BUILD)/casa_inicio.o
	$(CC) $(LDFLAGS) $^ $(LIBS) -o $@

menu.nsp: $(BUILD)/menu.elf menu.json
	mkdir -p $(BUILD)/exefs
	elf2nso $< $(BUILD)/exefs/main
	npdmtool menu.json $(BUILD)/exefs/main.npdm
	build_pfs0 $(BUILD)/exefs $@

# abre um .nro direto pela dash; vai dentro dela
$(BUILD)/abridor.elf: $(BUILD)/abridor.o
	$(CC) $(LDFLAGS) $^ -lnx -lm -o $@

# o mesmo programa com os dois números que a janela da eShop tem, conforme a versão do sistema
$(BUILD)/abridor-%.nsp: $(BUILD)/abridor.elf abridor/abridor.json
	mkdir -p $(BUILD)/abridor-$*
	elf2nso $< $(BUILD)/abridor-$*/main
	sed 's/010000000000100B/$*/' abridor/abridor.json > $(BUILD)/abridor-$*.json
	npdmtool $(BUILD)/abridor-$*.json $(BUILD)/abridor-$*/main.npdm
	build_pfs0 $(BUILD)/abridor-$* $@

# o carregador de homebrew que entra no lugar de um jogo instalado, com a memória toda (vai dentro da dash)
$(BUILD)/hbl.elf: hbl/main.c hbl/trampoline.s hbl/hbl.json | $(BUILD)
	$(CC) -g -O2 -Wall -ffunction-sections $(ARCH) -D__SWITCH__ -DVERSION='"v2.4.5-nossa"' -I$(LIBNX)/include hbl/main.c hbl/trampoline.s \
		-specs=$(LIBNX)/switch.specs -Wl,-wrap,exit -L$(LIBNX)/lib -lnx -o $@

$(BUILD)/hbl.nsp: $(BUILD)/hbl.elf hbl/hbl.json
	mkdir -p $(BUILD)/hbl
	elf2nso $< $(BUILD)/hbl/main
	npdmtool hbl/hbl.json $(BUILD)/hbl/main.npdm
	build_pfs0 $(BUILD)/hbl $@

$(BUILD)/cheio_switch.o: $(BUILD)/hbl.nsp

$(BUILD)/casa_switch.o: $(BUILD)/abridor-010000000000100B.nsp $(BUILD)/abridor-0100000000001042.nsp
$(BUILD)/ports.o: $(DASH)/frases.txt

$(BUILD)/tela_switch.o: $(BUILD)/tela_vert.dksh $(BUILD)/tela_frag.dksh

$(BUILD)/main.o $(BUILD)/nossa-dash.nacp: $(BUILD)/versao
$(BUILD)/versao: FORCE | $(BUILD)
	@echo '$(VERSAO)' | cmp -s - $@ || echo '$(VERSAO)' > $@
FORCE:

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/tela_vert.dksh: shaders/tela.vert | $(BUILD)
	uam -s vert -o $@ $<
$(BUILD)/tela_frag.dksh: shaders/tela.frag | $(BUILD)
	uam -s frag -o $@ $<

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD) nossa-dash.nro menu.nsp
.SECONDARY:
.PHONY: all clean FORCE
-include $(OBJETOS:.o=.d) $(BUILD)/abridor.d
