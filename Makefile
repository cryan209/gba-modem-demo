CC_ARM ?= clang
LD_ARM ?= arm-none-eabi-ld
OBJCOPY_ARM ?= arm-none-eabi-objcopy
DUPLEX ?= 0
PROFILE ?= $(if $(filter 1,$(DUPLEX)),4,0)
BIS ?= 0
NEGOTIATE ?= 0
AUDIO_DMA ?= 1
DMA_HALT ?= 1
ifeq ($(NEGOTIATE),1)
ifneq ($(DUPLEX),1)
$(error NEGOTIATE=1 requires DUPLEX=1)
endif
endif
ifeq ($(DUPLEX),1)
ifneq ($(PROFILE),4)
$(error DUPLEX=1 uses the measurement profile 4)
endif
ifneq ($(BIS),0)
$(error V.8bis is a separate demo)
endif
else ifeq ($(PROFILE),4)
$(error PROFILE=4 requires DUPLEX=1)
endif
BUILD ?= $(if $(filter 1,$(DUPLEX)),$(if $(filter 1,$(NEGOTIATE)),build/negotiated,build/duplex),$(if $(filter 1,$(BIS)),build/v8bis,$(if $(filter 0,$(PROFILE)),build,build/profile$(PROFILE))))
DEMO_FLAGS = -DGBA_PROFILE=$(PROFILE) $(if $(filter 1,$(DUPLEX)),-DGBA_DUPLEX,) $(if $(filter 1,$(BIS)),-DGBA_BIS_ONLY,) $(if $(filter 1,$(NEGOTIATE)),-DGBA_NEGOTIATE,)
INFO_OBJ = $(if $(filter 1,$(NEGOTIATE)),$(BUILD)/info_rx.o $(BUILD)/probe_rx.o $(BUILD)/sync_rx.o $(BUILD)/primary_rx.o $(BUILD)/pcm_train_rx.o $(BUILD)/dil_rx.o $(BUILD)/phase4_rx.o $(BUILD)/data_rx.o $(BUILD)/up_qam_rx.o $(BUILD)/up_bits.o,)
INFO_SRC = $(if $(filter 1,$(NEGOTIATE)),info_rx.c probe_rx.c sync_rx.c primary_rx.c pcm_train_rx.c dil_rx.c phase4_rx.c data_rx.c up_qam_rx.c up_bits.c,)
DUPLEX_OBJ = $(if $(filter 1,$(DUPLEX)),$(BUILD)/duplex_call.o $(BUILD)/v21_rx.o $(INFO_OBJ),)
DUPLEX_SRC = $(if $(filter 1,$(DUPLEX)),duplex_call.c v21_rx.c $(INFO_SRC),)
FIXTURES = up_tx.h up_tx_impl.h up_tx_tables.h up_bits_tables.h up_payload_source.h courier_dil_gain.h dil_profiles.h dil_profiles.inc protocol_fixture.h $(wildcard protocol_fixture_*.h) data_payload.h
CFLAGS_ARM = $(DEMO_FLAGS) $(if $(filter 1,$(AUDIO_DMA)),-DGBA_AUDIO_DMA $(if $(filter 1,$(DMA_HALT)),-DGBA_DMA_HALT,),) --target=arm-none-eabi -mcpu=arm7tdmi -marm -O2 -ffreestanding -fno-builtin -fno-stack-protector -Wall -Wextra $(if $(filter 1,$(NEGOTIATE)),-ffunction-sections -fdata-sections,)
.PHONY: all clean
all: $(BUILD)/baud-modem.gba
$(BUILD):
	mkdir -p $(BUILD)
# Switching audio output in the same build directory must rebuild its users.
$(BUILD)/audio-dma-$(AUDIO_DMA)-$(DMA_HALT): | $(BUILD)
	rm -f $(BUILD)/audio-dma-*
	touch $@
$(BUILD)/boot.o: boot.s | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
info_fir.h: gen_info_fir.py rrc_tables.h
	python3 gen_info_fir.py
probe_lut.h: gen_probe_lut.py sine256.h
	python3 gen_probe_lut.py
qpsk_fir.h: gen_qpsk_fir.py rrc_tables.h
	python3 gen_qpsk_fir.py
$(BUILD)/modem_tones.o: modem_tones.c modem_tones.h sine256.h $(FIXTURES) rrc_tables.h qpsk_fir.h probe_lut.h info_fir.h | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(BUILD)/duplex_call.o: duplex_call.c duplex_call.h up_qam_rx.h up_bits.h modem_tones.h v21_rx.h info_rx.h probe_rx.h sync_rx.h primary_rx.h cp_rx.h pcm_train_rx.h dil_rx.h phase4_rx.h data_rx.h $(FIXTURES) $(BUILD)/audio-dma-$(AUDIO_DMA)-$(DMA_HALT) | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
dil_profiles.inc: gen_dil_profiles.py courier_dil_gain.h $(wildcard protocol_fixture_*.h)
	python3 gen_dil_profiles.py
primary_rx_tables.h: gen_primary_rx.py
	python3 gen_primary_rx.py
$(BUILD)/pcm_train_rx.o: pcm_train_rx.c pcm_train_rx.h | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
dil_rx_tables.h: gen_dil_rx.py protocol_fixture_4.h
	python3 gen_dil_rx.py
$(BUILD)/dil_rx.o: dil_rx.c dil_rx.h dil_rx_tables.h $(FIXTURES) | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(BUILD)/phase4_rx.o: phase4_rx.c phase4_rx.h | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
data_payload.h: gen_data_payload.py protocol_fixture_4.h
	python3 gen_data_payload.py
tx_frame_log.h: data_payload.h
	@test -f $@ || python3 gen_data_payload.py
hdlc_rx_tables.h: gen_hdlc_rx.py
	python3 gen_hdlc_rx.py
data_slice_tables.h: gen_data_slice.py
	python3 gen_data_slice.py
$(BUILD)/data_rx.o: data_rx.c data_rx.h hdlc_rx_tables.h data_slice_tables.h | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
ja_rules.h: gen_ja_rules.py
	python3 gen_ja_rules.py
up_qam_tables.h: gen_up_qam.py rrc_tables.h
	python3 gen_up_qam.py
up_hdlc_tables.h: gen_up_hdlc.py
	python3 gen_up_hdlc.py
up_payload_source.h: gen_up_payload.py protocol_fixture_4.h
	python3 gen_up_payload.py
up_payload_expect.h: up_payload_source.h
	@test -f $@ || python3 gen_up_payload.py
# Overlay code must not jump via absolute ROM-address tables.
$(BUILD)/up_bits.o: up_bits.c up_bits.h up_bits_tables.h up_hdlc_tables.h | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -fno-jump-tables -c $< -o $@
$(BUILD)/up_qam_rx.o: up_qam_rx.c up_qam_rx.h up_bits.h up_qam_tables.h $(FIXTURES) | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(BUILD)/primary_rx.o: primary_rx.c primary_rx.h cp_rx.h primary_rx_tables.h ja_rules.h dil_profiles.h | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(BUILD)/sync_rx.o: sync_rx.c sync_rx.h | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(BUILD)/probe_rx.o: probe_rx.c probe_rx.h $(BUILD)/audio-dma-$(AUDIO_DMA)-$(DMA_HALT) | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(BUILD)/info_rx.o: info_rx.c info_rx.h sine256.h | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(BUILD)/v21_rx.o: v21_rx.c v21_rx.h | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
aux_font_rows.h data_label_rows.h: gen_aux_font.py font5x7.h
	python3 gen_aux_font.py
$(BUILD)/gba_main.o: gba_main.c aux_font_rows.h data_label_rows.h tx_frame_log.h modem_tones.h demo.h duplex_call.h up_qam_rx.h up_bits.h v21_rx.h info_rx.h probe_rx.h sync_rx.h primary_rx.h cp_rx.h pcm_train_rx.h dil_rx.h phase4_rx.h data_rx.h font5x7.h $(FIXTURES) $(BUILD)/audio-dma-$(AUDIO_DMA)-$(DMA_HALT) | $(BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(BUILD)/baud-modem.elf: $(BUILD)/boot.o $(BUILD)/modem_tones.o $(BUILD)/gba_main.o $(DUPLEX_OBJ) gba.ld
	$(LD_ARM) $(if $(filter 1,$(NEGOTIATE)),--gc-sections,) -T gba.ld -Map $(BUILD)/baud-modem.map $(filter %.o,$^) -o $@
$(BUILD)/baud-modem.gba: $(BUILD)/baud-modem.elf fix_header.py
	$(OBJCOPY_ARM) -O binary $< $@
	python3 fix_header.py $@
clean:
	rm -rf $(BUILD)

MGBA_PREFIX ?= /opt/homebrew/opt/mgba
.PHONY: test test-v21 test-negotiation test-ui
$(BUILD)/test_ui_mgba: test_ui_mgba.c up_payload_expect.h font5x7.h modem_tones.h dil_profiles.h | $(BUILD)
	$(CC) -O2 -I$(MGBA_PREFIX)/include test_ui_mgba.c -L$(MGBA_PREFIX)/lib -lmgba -Wl,-rpath,$(MGBA_PREFIX)/lib -o $@
test-ui: $(BUILD)/baud-modem.gba $(BUILD)/test_ui_mgba
	$(BUILD)/test_ui_mgba $(BUILD)/baud-modem.gba
$(BUILD)/test_mgba: test_mgba.c up_payload_expect.h modem_tones.c $(DUPLEX_SRC) up_qam_rx.h up_bits.h up_bits_tables.h up_hdlc_tables.h up_qam_tables.h demo.h duplex_call.h up_qam_rx.h up_bits.h v21_rx.h info_rx.h probe_rx.h sync_rx.h primary_rx.h cp_rx.h pcm_train_rx.h dil_rx.h phase4_rx.h data_rx.h hdlc_rx_tables.h data_slice_tables.h dil_rx_tables.h primary_rx_tables.h ja_rules.h modem_tones.h sine256.h $(FIXTURES) rrc_tables.h qpsk_fir.h probe_lut.h info_fir.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -I$(MGBA_PREFIX)/include test_mgba.c modem_tones.c $(DUPLEX_SRC) -L$(MGBA_PREFIX)/lib -lmgba -Wl,-rpath,$(MGBA_PREFIX)/lib -o $@
$(BUILD)/test_v21_rx: test_v21_rx.c v21_rx.c v21_rx.h | $(BUILD)
	$(CC) -O2 -Wall -Wextra test_v21_rx.c v21_rx.c -lm -o $@
test-v21: $(BUILD)/test_v21_rx
	$(BUILD)/test_v21_rx
$(BUILD)/test_negotiation: test_negotiation.c up_payload_expect.h up_qam_rx.c up_bits.c modem_tones.c duplex_call.c v21_rx.c info_rx.c probe_rx.c sync_rx.c primary_rx.c pcm_train_rx.c dil_rx.c phase4_rx.c data_rx.c data_rx.h up_qam_rx.h up_bits.h up_bits_tables.h up_hdlc_tables.h up_qam_tables.h hdlc_rx_tables.h data_slice_tables.h phase4_rx.h dil_rx.h dil_rx_tables.h pcm_train_rx.h primary_rx.h cp_rx.h primary_rx_tables.h ja_rules.h sync_rx.h info_rx.h probe_rx.h demo.h duplex_call.h up_qam_rx.h up_bits.h v21_rx.h $(FIXTURES) rrc_tables.h qpsk_fir.h probe_lut.h info_fir.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -Wall -Wextra test_negotiation.c up_qam_rx.c up_bits.c modem_tones.c duplex_call.c v21_rx.c info_rx.c probe_rx.c sync_rx.c primary_rx.c pcm_train_rx.c dil_rx.c phase4_rx.c data_rx.c -o $@
$(BUILD)/test_info_rx: test_info_rx.c modem_tones.c info_rx.c info_rx.h $(FIXTURES) rrc_tables.h qpsk_fir.h probe_lut.h info_fir.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -Wall -Wextra test_info_rx.c modem_tones.c info_rx.c -lm -o $@
$(BUILD)/test_probe_rx: test_probe_rx.c probe_rx.c probe_rx.h | $(BUILD)
	$(CC) -O2 -Wall -Wextra test_probe_rx.c probe_rx.c -lm -o $@
$(BUILD)/test_sync_rx: test_sync_rx.c modem_tones.c sync_rx.c sync_rx.h primary_rx.h cp_rx.h pcm_train_rx.h dil_rx.h phase4_rx.h data_rx.h $(FIXTURES) rrc_tables.h qpsk_fir.h probe_lut.h info_fir.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -Wall -Wextra test_sync_rx.c modem_tones.c sync_rx.c -lm -o $@
$(BUILD)/test_primary_rx: test_primary_rx.c modem_tones.c primary_rx.c primary_rx.h cp_rx.h primary_rx_tables.h ja_rules.h $(FIXTURES) rrc_tables.h qpsk_fir.h probe_lut.h info_fir.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -Wall -Wextra test_primary_rx.c modem_tones.c primary_rx.c -lm -o $@
EICON_ORACLES ?= $(HOME)/v90modem/reference-data/artifacts/eicon-digital-downstream
$(BUILD)/test_pcm_train_rx: test_pcm_train_rx.c pcm_train_rx.c pcm_train_rx.h | $(BUILD)
	$(CC) -O2 -Wall -Wextra test_pcm_train_rx.c pcm_train_rx.c -o $@
$(BUILD)/test_dil_rx: test_dil_rx.c modem_tones.c dil_rx.c dil_rx.h dil_rx_tables.h $(FIXTURES) rrc_tables.h qpsk_fir.h probe_lut.h info_fir.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -Wall -Wextra test_dil_rx.c modem_tones.c dil_rx.c -o $@
$(BUILD)/test_phase4_rx: test_phase4_rx.c phase4_rx.c phase4_rx.h | $(BUILD)
	$(CC) -O2 -Wall -Wextra test_phase4_rx.c phase4_rx.c -o $@
$(BUILD)/test_packed_mapper: test_packed_mapper.c modem_tones.c modem_tones.h rrc_tables.h qpsk_fir.h $(FIXTURES) probe_lut.h info_fir.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -Wall -Wextra test_packed_mapper.c -o $@
$(BUILD)/test_data_rx: test_data_rx.c data_rx.c data_rx.h hdlc_rx_tables.h data_slice_tables.h | $(BUILD)
	$(CC) -O2 -Wall -Wextra test_data_rx.c data_rx.c -o $@
$(BUILD)/test_cp_rx: test_cp_rx.c primary_rx.c modem_tones.c cp_rx.h primary_rx.h primary_rx_tables.h $(FIXTURES) rrc_tables.h qpsk_fir.h probe_lut.h info_fir.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -Wall -Wextra test_cp_rx.c primary_rx.c modem_tones.c -lm -o $@
$(BUILD)/test_up_qam: test_up_qam.c modem_tones.c up_qam_rx.c up_bits.c up_payload_source.h up_payload_expect.h up_hdlc_tables.h up_varied.h up_qam_rx.h up_bits.h up_bits_tables.h up_hdlc_tables.h up_qam_tables.h $(FIXTURES) rrc_tables.h qpsk_fir.h probe_lut.h info_fir.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -Wall -Wextra test_up_qam.c modem_tones.c up_qam_rx.c up_bits.c -lm -o $@
$(BUILD)/test_up_tx: test_up_tx.c $(FIXTURES) up_varied.h | $(BUILD)
	$(CC) $(DEMO_FLAGS) -O2 -Wall -Wextra test_up_tx.c -o $@
test-negotiation: $(BUILD)/test_up_tx $(BUILD)/test_up_qam $(BUILD)/test_cp_rx $(BUILD)/test_data_rx $(BUILD)/test_packed_mapper $(BUILD)/test_phase4_rx $(BUILD)/test_dil_rx $(BUILD)/test_negotiation $(BUILD)/test_info_rx $(BUILD)/test_probe_rx $(BUILD)/test_sync_rx $(BUILD)/test_primary_rx $(BUILD)/test_pcm_train_rx
	$(BUILD)/test_up_tx
	$(BUILD)/test_up_qam
	$(BUILD)/test_cp_rx
	$(BUILD)/test_negotiation
	$(BUILD)/test_dil_rx
	$(BUILD)/test_phase4_rx
	$(BUILD)/test_packed_mapper
	$(BUILD)/test_data_rx
	$(BUILD)/test_info_rx
	$(BUILD)/test_probe_rx
	$(BUILD)/test_sync_rx
	$(BUILD)/test_primary_rx
	$(BUILD)/test_pcm_train_rx $(if $(wildcard $(EICON_ORACLES)/call1-connect-32000.ulaw),"$(EICON_ORACLES)",)
test: $(BUILD)/baud-modem.gba $(BUILD)/test_mgba $(if $(filter 1,$(DUPLEX)),test-v21,) $(if $(filter 1,$(NEGOTIATE)),test-negotiation,)
	$(BUILD)/test_mgba $(BUILD)/baud-modem.gba $(BUILD)/actual-speaker.wav
	$(if $(filter 1,$(DUPLEX)),python3 verify_duplex.py $(BUILD)/actual-speaker.wav,python3 verify_audio.py $(BUILD)/actual-speaker.wav $(PROFILE) $(BIS))

.PHONY: test-dma
test-dma:
	$(MAKE) DUPLEX=1 NEGOTIATE=1 AUDIO_DMA=0 BUILD=build/dma-poll all build/dma-poll/test_mgba
	$(MAKE) DUPLEX=1 NEGOTIATE=1 AUDIO_DMA=1 DMA_HALT=0 BUILD=build/dma all build/dma/test_mgba
	$(MAKE) DUPLEX=1 NEGOTIATE=1 AUDIO_DMA=1 DMA_HALT=1 BUILD=build/dma-halt all build/dma-halt/test_mgba
	BAUD_CYCLE_PROFILE=1 build/dma-poll/test_mgba build/dma-poll/baud-modem.gba build/dma-poll/actual-speaker.wav
	BAUD_CYCLE_PROFILE=1 build/dma/test_mgba build/dma/baud-modem.gba build/dma/actual-speaker.wav
	BAUD_CYCLE_PROFILE=1 build/dma-halt/test_mgba build/dma-halt/baud-modem.gba build/dma-halt/actual-speaker.wav
	python3 verify_dma_audio.py build/dma-poll/actual-speaker.wav build/dma/actual-speaker.wav
	python3 verify_dma_audio.py build/dma/actual-speaker.wav build/dma-halt/actual-speaker.wav

.PHONY: profiles
profiles:
	$(MAKE) test PROFILE=0 BUILD=build/profile0
	$(MAKE) test PROFILE=1 BUILD=build/profile1
	$(MAKE) test PROFILE=2 BUILD=build/profile2
	$(MAKE) test PROFILE=3 BUILD=build/profile3
	$(MAKE) test PROFILE=0 BIS=1 BUILD=build/v8bis

# Four native-engine reference calls in one selectable stereo cartridge.
COMPARE_BUILD = build/compare
.PHONY: comparison test-comparison
comparison: $(COMPARE_BUILD)/baud-modem-comparison.gba
$(COMPARE_BUILD):
	mkdir -p $@
reference_calls.S: gen_reference.py reference/manifest.json $(wildcard reference/*.ulaw)
	python3 gen_reference.py
reference_calls.h: reference_calls.S
	@test -f $@ || python3 gen_reference.py
$(COMPARE_BUILD)/boot.o: boot.s | $(COMPARE_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(COMPARE_BUILD)/reference_calls.o: reference_calls.S $(wildcard reference/*.ulaw) | $(COMPARE_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(COMPARE_BUILD)/compare_audio.o: compare_audio.c compare_audio.h reference_calls.h sine256.h info_monitor.h info_rx.h | $(COMPARE_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(COMPARE_BUILD)/compare_main.o: compare_main.c compare_audio.h font5x7.h info_monitor.h info_rx.h | $(COMPARE_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(COMPARE_BUILD)/info_rx.o: info_rx.c info_rx.h | $(COMPARE_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(COMPARE_BUILD)/info_monitor.o: info_monitor.c info_monitor.h info_rx.h | $(COMPARE_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(COMPARE_BUILD)/compare.elf: $(COMPARE_BUILD)/boot.o $(COMPARE_BUILD)/reference_calls.o $(COMPARE_BUILD)/compare_audio.o $(COMPARE_BUILD)/compare_main.o $(COMPARE_BUILD)/info_rx.o $(COMPARE_BUILD)/info_monitor.o gba.ld
	$(LD_ARM) -T gba.ld -Map $(COMPARE_BUILD)/compare.map $(filter %.o,$^) -o $@
$(COMPARE_BUILD)/baud-modem-comparison.gba: $(COMPARE_BUILD)/compare.elf fix_header.py
	$(OBJCOPY_ARM) -O binary $< $@
	python3 fix_header.py $@
$(COMPARE_BUILD)/test_compare: test_compare.c compare_audio.h $(wildcard reference/*.ulaw) | $(COMPARE_BUILD)
	$(CC) -O2 -I$(MGBA_PREFIX)/include test_compare.c -L$(MGBA_PREFIX)/lib -lmgba -Wl,-rpath,$(MGBA_PREFIX)/lib -o $@
$(COMPARE_BUILD)/test_info_monitor: test_info_monitor.c info_monitor.c info_rx.c info_monitor.h info_rx.h sine256.h | $(COMPARE_BUILD)
	$(CC) -O2 -Wall -Wextra test_info_monitor.c info_monitor.c info_rx.c -o $@
test-comparison: comparison $(COMPARE_BUILD)/test_compare $(COMPARE_BUILD)/test_info_monitor
	python3 gen_reference.py
	$(COMPARE_BUILD)/test_info_monitor
	$(COMPARE_BUILD)/test_compare $(COMPARE_BUILD)/baud-modem-comparison.gba
	python3 verify_reference.py

V32_BUILD = build/v32-live
.PHONY: v32-live test-v32-live
v32-live: $(V32_BUILD)/baud-modem-v32bis-live.gba
$(V32_BUILD):
	mkdir -p $@
$(V32_BUILD)/boot.o: boot.s | $(V32_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(V32_BUILD)/main.o: compare_main.c v32_live.h v21_rx.h v32_rate_rx.h v32_qam_rx.h font5x7.h | $(V32_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -DGBA_V32_LIVE -c $< -o $@
$(V32_BUILD)/live.o: v32_live.c v32_live.h v32_fixture.h v21_rx.h v32_rate_rx.h v32_qam_rx.h sine256.h reverse6.h | $(V32_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(V32_BUILD)/v21_rx.o: v21_rx.c v21_rx.h | $(V32_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -DGBA_V32_LIVE -c $< -o $@
$(V32_BUILD)/rate_rx.o: v32_rate_rx.c v32_rate_rx.h v32_qam_rx.h sine256.h | $(V32_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(V32_BUILD)/qam_rx.o: v32_qam_rx.c v32_qam_rx.h v32_qam_tables.h reverse6.h | $(V32_BUILD)
	$(CC_ARM) $(CFLAGS_ARM) -c $< -o $@
$(V32_BUILD)/live.elf: $(V32_BUILD)/boot.o $(V32_BUILD)/main.o $(V32_BUILD)/live.o $(V32_BUILD)/v21_rx.o $(V32_BUILD)/rate_rx.o $(V32_BUILD)/qam_rx.o gba.ld
	$(LD_ARM) -T gba.ld -Map $(V32_BUILD)/live.map $(filter %.o,$^) -o $@
$(V32_BUILD)/baud-modem-v32bis-live.gba: $(V32_BUILD)/live.elf fix_header.py
	$(OBJCOPY_ARM) -O binary $< $@
	python3 fix_header.py $@
$(V32_BUILD)/test_v32_live: test_v32_live.c v32_live.c v21_rx.c v32_rate_rx.c v32_qam_rx.c v32_fixture.h v32_live.h v21_rx.h v32_rate_rx.h v32_qam_rx.h v32_qam_tables.h reverse6.h | $(V32_BUILD)
	$(CC) -O2 -I$(MGBA_PREFIX)/include test_v32_live.c v32_live.c v21_rx.c v32_rate_rx.c v32_qam_rx.c -L$(MGBA_PREFIX)/lib -lmgba -Wl,-rpath,$(MGBA_PREFIX)/lib -o $@
$(V32_BUILD)/test_v32_v21_rx: test_v21_rx.c v21_rx.c v21_rx.h | $(V32_BUILD)
	$(CC) -O2 -Wall -Wextra test_v21_rx.c v21_rx.c -lm -o $@
$(V32_BUILD)/test_v32_rate_rx: test_v32_rate_rx.c v32_rate_rx.c v32_rate_rx.h | $(V32_BUILD)
	$(CC) -O2 -Wall -Wextra test_v32_rate_rx.c v32_rate_rx.c -lm -o $@
$(V32_BUILD)/test_v32_qam_rx: test_v32_qam_rx.c v32_rate_rx.c v32_qam_rx.c v32_rate_rx.h v32_qam_rx.h v32_qam_tables.h reverse6.h v32_fixture.h | $(V32_BUILD)
	$(CC) -O2 -Wall -Wextra test_v32_qam_rx.c v32_rate_rx.c v32_qam_rx.c -lm -o $@
test-v32-live: v32-live $(V32_BUILD)/test_v32_live $(V32_BUILD)/test_v32_v21_rx $(V32_BUILD)/test_v32_rate_rx $(V32_BUILD)/test_v32_qam_rx
	$(V32_BUILD)/test_v32_v21_rx
	$(V32_BUILD)/test_v32_rate_rx
	$(V32_BUILD)/test_v32_qam_rx
	$(V32_BUILD)/test_v32_live $(V32_BUILD)/baud-modem-v32bis-live.gba
	python3 verify_v32_live.py

# Native Nintendo DS: no changes to the GBA cartridge targets.
.PHONY: nds
nds:
	$(MAKE) -f nds/Makefile BUILD=build/nds CC_ARM="$(CC_ARM)" LD_ARM="$(LD_ARM)" OBJCOPY_ARM="$(OBJCOPY_ARM)"
