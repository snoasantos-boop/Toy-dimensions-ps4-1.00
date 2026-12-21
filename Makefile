# Compila legodimensions_toypad.prx com o OpenOrbis PS4 Toolchain + GoldHEN Plugins SDK.
#
#   export OO_PS4_TOOLCHAIN=/caminho/OpenOrbis-PS4-Toolchain
#   git submodule add https://github.com/GoldHEN/GoldHEN_Plugins_SDK third_party/GoldHEN_Plugins_SDK
#   make            -> build/legodimensions_toypad.prx
#   make test       -> testes do núcleo no PC
#
# Se o link/fself falhar com a sua versão do toolchain, compare as flags com o Makefile de
# qualquer plugin oficial em https://github.com/GoldHEN/GoldHEN_Plugins_Repository .

TARGET   := legodimensions_toypad
SDK      ?= third_party/GoldHEN_Plugins_SDK
TC       ?= $(OO_PS4_TOOLCHAIN)
BUILD    := build

SRC_PLUGIN := plugin/main.c plugin/usb_hooks.c core/toypad_core.c
SRC_SDK    := $(wildcard $(SDK)/source/*.c)
OBJS       := $(patsubst %.c,$(BUILD)/%.o,$(SRC_PLUGIN) $(SRC_SDK))

CC      := clang
LD      := ld.lld
CFLAGS  := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -Wall \
           -isysroot $(TC) -isystem $(TC)/include -isystem $(TC)/include/c++/v1 \
           -Icore -Iplugin -I$(SDK)/include -DPRX_BUILD
LDFLAGS := -m elf_x86_64 -pie --script $(TC)/link.x --eh-frame-hdr -L$(TC)/lib
LIBS    := -lc -lkernel
CRT     := $(BUILD)/crtprx.o

all: $(BUILD)/$(TARGET).prx

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(CRT): $(SDK)/crt/crtprx.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).oelf: $(OBJS) $(CRT)
	$(LD) $(LDFLAGS) $(OBJS) $(CRT) $(LIBS) -o $@

$(BUILD)/$(TARGET).prx: $(BUILD)/$(TARGET).oelf
	$(TC)/bin/linux/create-fself -in=$< -out=$(BUILD)/$(TARGET).out --lib=$@ --paid 0x3800000000000011

test:
	$(MAKE) -C tests

tools:
	cc -O2 -Wall -o gen_tag tools/gen_tag.c core/toypad_core.c

clean:
	rm -rf $(BUILD) gen_tag
	$(MAKE) -C tests clean

.PHONY: all test tools clean
