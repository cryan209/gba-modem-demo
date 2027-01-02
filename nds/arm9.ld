ENTRY(_start)
SECTIONS {
  . = 0x02000000;
  .text : { KEEP(*(.text.boot)) *(.text*) *(.romtext*) *(.rxhot*) *(.txhot*) }
  .rodata : { *(.rodata*) *(.romsymbols*) }
  .data : { *(.data*) *(.ewram_init*) }
  . = ALIGN(4);
  .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(.ewram*) *(COMMON) . = ALIGN(4); __bss_end = .; }
  __up_rx_code_start = 0; __up_rx_code_end = 0;
  __up_tx_code_start = 0; __up_tx_code_end = 0;
  __training_overlay_start = 0; __training_overlay_end = 0; __training_overlay_load = 0; __late_overlay_end = 0;
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) *(.note*) }
  ASSERT(__bss_end <= 0x022e0000, "ARM9 data overlaps stack")
}
