ENTRY(_start)
MEMORY {
  ROM (rx) : ORIGIN = 0x08000000, LENGTH = 32M
  IWRAM (rwx) : ORIGIN = 0x03000000, LENGTH = 32K
  EWRAM (rw) : ORIGIN = 0x02001000, LENGTH = 252K
}
SECTIONS {
  .rom : { KEEP(*(.gba_header)) KEEP(*(.text.boot)) *(.romsymbols) *(.rodata.str1.1) *(.romtext) . = ALIGN(4); __up_tx_code_start = .; *(.txhot) . = ALIGN(4); __up_tx_code_end = .; __up_rx_code_start = .; *(.rxhot) . = ALIGN(4); __up_rx_code_end = .; } > ROM
  .iwram : AT(LOADADDR(.rom) + SIZEOF(.rom)) {
    __iwram_start = .;
    /* The analogue/CP receivers and synchronization code are no longer
       called after CP' qualifies. Their SRAM becomes the data FIR cache. */
    __training_overlay_start = .;
    *primary_rx.o(.text*) *sync_rx.o(.text*) *info_rx.o(.text*) *probe_rx.o(.text*)
    *pcm_train_rx.o(.text*) *dil_rx.o(.text*)
    *duplex_call.o(.text.receive_cp .text.receive_down .text.receive_info)
    *v21_rx.o(.text.v21_rx_push)
    . = ALIGN(4); __training_overlay_end = .;
    /* Phase 4 RX is dead before upstream B1 begins. Reuse its code
       for the small upstream line ring, restore it on redial. */
    __late_overlay_start = .;
    *phase4_rx.o(.text*) *duplex_call.o(.text.receive_p4)
    . = MAX(., __late_overlay_start + (DEFINED(tones_overlay_state) ? 552 : 0));
    . = ALIGN(4); __late_overlay_end = .;
    *(.text*) *(.rodata*) *(.data*) . = ALIGN(4); __iwram_end = .;
  } > IWRAM
  __iwram_load = LOADADDR(.iwram);
  __training_overlay_load = __iwram_load + (__training_overlay_start - __iwram_start);
  .bss (NOLOAD) : {
    __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .;
  } > IWRAM
  .ewram_init : AT(LOADADDR(.iwram) + SIZEOF(.iwram)) {
    __ewram_init_start = .; *(.ewram_init) . = ALIGN(4); __ewram_init_end = .;
  } > EWRAM
  __ewram_init_load = LOADADDR(.ewram_init);
  .ewram (NOLOAD) : { *(.ewram) } > EWRAM
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) *(.note*) }
  ASSERT(!DEFINED(tones_overlay_state) || (__training_overlay_end - __training_overlay_start) >= (4588 + (__up_tx_code_end - __up_tx_code_start) + (__up_rx_code_end - __up_rx_code_start)), "data overlay exceeds trained receiver region")
  ASSERT(__bss_end <= 0x03007000, "IWRAM leaves less than 4 KiB stack")
}
