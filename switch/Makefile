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
FONTES   := $(addprefix $(DASH)/,main.c ui.c covers.c looks.c work.c community.c update.c tls.c ftp.c pipe.c ports.c package.c) comum.c ausente.c sistema_switch.c casa_switch.c perfis_switch.c ensaio.c rede.c tela_switch.c
OBJETOS  := $(addprefix $(BUILD)/,$(notdir $(FONTES:.c=.o)))
VPATH    := $(DASH) . abridor

ARCH     := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS   := -std=gnu23 -O2 -g -Wall -Wextra -Wframe-larger-than=60000 -Wno-unused-function -Wno-format-truncation -ffunction-sections -fdata-sections $(ARCH) \
            -D__SWITCH__ -D_GNU_SOURCE= -DNOSSA_SWITCH -DNOSSA_VERSAO='"$(VERSAO)"' -include caminho.h -Iinc -I. -I$(DASH) -I$(LIBNX)/include -I$(DEVKITPRO)/portlibs/switch/include --embed-dir=$(BUILD) --embed-dir=$(DASH)
LDFLAGS  := -specs=$(LIBNX)/switch.specs -g $(ARCH) -Wl,--gc-sections -L$(LIBNX)/lib -L$(DEVKITPRO)/portlibs/switch/lib
LIBS     := -lmbedtls -lmbedx509 -lmbedcrypto -lz -ldeko3dd -lnx -lm

all: nossa-dash.nro menu.nsp

nossa-dash.nro: $(BUILD)/nossa-dash.elf $(BUILD)/nossa-dash.nacp
	elf2nro $< $@ --icon=$(LIBNX)/default_icon.jpg --nacp=$(BUILD)/nossa-dash.nacp

$(BUILD)/nossa-dash.nacp: Makefile | $(BUILD)
	nacptool --create "Nossa Dash (teste)" "Nossa Dash" "$(VERSAO)" $@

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

# o que entra no lugar de um jogo, para o programa ter a memória toda; o número do jogo é posto na hora
$(BUILD)/abridor-app.o: abridor/abridor.c | $(BUILD)
	$(CC) $(CFLAGS) -DNO_APLICATIVO -c $< -o $@

$(BUILD)/abridor-app.elf: $(BUILD)/abridor-app.o
	$(CC) $(LDFLAGS) $^ -lnx -lm -o $@

$(BUILD)/aplicativo.nsp: $(BUILD)/abridor-app.elf abridor/aplicativo.json
	mkdir -p $(BUILD)/aplicativo
	elf2nso $< $(BUILD)/aplicativo/main
	npdmtool abridor/aplicativo.json $(BUILD)/aplicativo/main.npdm
	build_pfs0 $(BUILD)/aplicativo $@

$(BUILD)/casa_switch.o: $(BUILD)/aplicativo.nsp $(BUILD)/abridor-010000000000100B.nsp $(BUILD)/abridor-0100000000001042.nsp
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
