ENTRY(prepare)
SECTIONS {
 . = 0x10000;
 .text : { *(.text*) *(.romtext*) *(.rxhot*) *(.txhot*) }
 .rodata : { *(.rodata*) *(.romsymbols*) }
 .data : { *(.data*) *(.ewram_init*) }
 .bss (NOLOAD) : { *(.bss*) *(.ewram*) *(COMMON) }
 __up_rx_code_start = 0; __up_rx_code_end = 0;
 __up_tx_code_start = 0; __up_tx_code_end = 0;
 __training_overlay_start = 0; __training_overlay_end = 0; __training_overlay_load = 0; __late_overlay_end = 0;
}
