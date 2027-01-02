# Native DS build; run from repository root: make -f nds/Makefile
CC_ARM ?= clang
LD_ARM ?= arm-none-eabi-ld
OBJCOPY_ARM ?= arm-none-eabi-objcopy
NDSTOOL ?= ndstool
BUILD ?= build/nds
DEFS = -DGBA_DUPLEX -DGBA_NEGOTIATE -DGBA_PROFILE=4
COMMON = --target=arm-none-eabi -marm -O2 -ffreestanding -fno-builtin -fno-stack-protector -ffunction-sections -fdata-sections -fno-jump-tables -Wall -Wextra -I.
DSP = modem_tones duplex_call v21_rx info_rx probe_rx sync_rx primary_rx pcm_train_rx dil_rx phase4_rx data_rx up_qam_rx up_bits
OBJ9 = $(addprefix $(BUILD)/,$(addsuffix .o,$(DSP))) $(BUILD)/arm9_main.o $(BUILD)/boot9.o
OBJ7 = $(BUILD)/boot7.o $(BUILD)/arm7_audio.o
.PHONY: all
all: $(BUILD)/baud-modem.nds
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: %.c | $(BUILD)
	$(CC_ARM) $(COMMON) -mcpu=arm946e-s $(DEFS) -MMD -MP -c $< -o $@
$(BUILD)/arm9_main.o: nds/arm9_main.c nds/nds_shared.h | $(BUILD)
	$(CC_ARM) $(COMMON) -mcpu=arm946e-s $(DEFS) -MMD -MP -c $< -o $@
$(BUILD)/boot9.o: nds/boot9.s | $(BUILD)
	$(CC_ARM) --target=arm-none-eabi -marm -mcpu=arm946e-s -c $< -o $@
$(BUILD)/boot7.o: nds/boot7.s | $(BUILD)
	$(CC_ARM) --target=arm-none-eabi -marm -mcpu=arm7tdmi -c $< -o $@
$(BUILD)/arm7_audio.o: nds/arm7_audio.c nds/nds_shared.h | $(BUILD)
	$(CC_ARM) --target=arm-none-eabi -marm -mcpu=arm7tdmi -c $< -o $@
$(BUILD)/arm9.elf: $(OBJ9) nds/arm9.ld
	$(LD_ARM) --gc-sections -T nds/arm9.ld -Map $(BUILD)/arm9.map $(OBJ9) -o $@
$(BUILD)/arm7.elf: $(OBJ7) nds/arm7.ld
	$(LD_ARM) --gc-sections -T nds/arm7.ld -Map $(BUILD)/arm7.map $(OBJ7) -o $@
$(BUILD)/%.bin: $(BUILD)/%.elf
	$(OBJCOPY_ARM) -O binary $< $@
$(BUILD)/baud-modem.nds: $(BUILD)/arm9.bin $(BUILD)/arm7.bin nds/Makefile
	$(NDSTOOL) -c $@ -9 $(BUILD)/arm9.bin -7 $(BUILD)/arm7.bin -r9 0x02000000 -e9 0x02000000 -r7 0x03800000 -e7 0x03800000 -h 0x200 -g '####' 00 'BAUD MODEM'
-include $(wildcard $(BUILD)/*.d)
