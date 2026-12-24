# Digimon Rumble Arena for New 3DS. Needs devkitARM with citro2d, makerom and bannertool.
# gen/ is made from the player's own disc by ../tools (see BUILD.txt); it is not shipped.
export DEVKITPRO ?= /opt/devkitpro
DEVKITARM := $(DEVKITPRO)/devkitARM
MAKEROM ?= makerom
BANNERTOOL ?= bannertool
VERSION := v1.0
O := build
NAME := $(O)/DigimonRumbleArena
CC := $(DEVKITARM)/bin/arm-none-eabi-gcc
ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CF := $(ARCH) -std=gnu11 -O2 -fno-common -fno-strict-aliasing -fno-stack-protector -mword-relocations -D__3DS__ -DGPU_THREAD -Wall -Wno-misleading-indentation -Wno-unused-label -Wno-parentheses -Wno-unused-but-set-variable -Wno-unused-variable -Wno-unused-function -Wno-format -Isrc -Igen -I$(DEVKITPRO)/libctru/include -I$(DEVKITPRO)/portlibs/3ds/include
CORE := $(patsubst %,$(O)/src/%.o,state_begin hw kernel gte gpu spu cd mdec quick state_end)
GEN := $(patsubst %.c,$(O)/%.o,$(wildcard gen/*.c))
OTHER := $(patsubst %,$(O)/src/%.o,disc boot)
all: $(NAME).cia $(NAME).3dsx
$(O)/%.o: %.c src/hw.h src/recomp.h
	@mkdir -p $(dir $@)
	$(CC) $(CF) -c $< -o $@
$(O)/core.o: $(CORE)
	$(CC) $(ARCH) -nostdlib -r $(CORE) -o $@
# save states only fit the build that made them
$(O)/build_id.h: $(O)/core.o $(GEN) $(OTHER) src/state.c src/main_3ds.c
	echo "#define BUILD_ID \"$(VERSION)-$$(cat $^ | sha1sum | cut -c1-12)\"" > $@
$(O)/src/state.o $(O)/src/main_3ds.o: CF += -include $(O)/build_id.h -DVERSION=\"$(VERSION)\"
$(O)/src/state.o $(O)/src/main_3ds.o: $(O)/build_id.h
$(NAME).elf: $(O)/core.o $(GEN) $(OTHER) $(O)/src/state.o $(O)/src/main_3ds.o
	$(CC) $(ARCH) -specs=3dsx.specs $^ -L$(DEVKITPRO)/libctru/lib -L$(DEVKITPRO)/portlibs/3ds/lib -lcitro2d -lcitro3d -lctru -lm -Wl,-Map,$(NAME).map -o $@
$(NAME).smdh: meta/icon.png
	$(BANNERTOOL) makesmdh -s "Digimon Rumble Arena" -l "Digimon Rumble Arena for 3DS $(VERSION) - native port" -p "$(VERSION)" -i $< -f visible,allow3d,recordusage -o $@
$(NAME).bnr: meta/banner.png meta/banner.wav
	$(BANNERTOOL) makebanner -i meta/banner.png -a meta/banner.wav -o $@
$(NAME).cia: $(NAME).elf $(NAME).smdh $(NAME).bnr meta/app.rsf
	$(MAKEROM) -f cia -o $@ -elf $(NAME).elf -rsf meta/app.rsf -icon $(NAME).smdh -banner $(NAME).bnr -exefslogo -target t
$(NAME).3dsx: $(NAME).elf $(NAME).smdh
	$(DEVKITPRO)/tools/bin/3dsxtool $< $@ --smdh=$(NAME).smdh
clean:
	rm -rf $(O)
