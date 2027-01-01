ENTRY(_start)
MEMORY {
  ROM (rx) : ORIGIN = 0x08000000, LENGTH = 32M
  IWRAM (rwx) : ORIGIN = 0x03000000, LENGTH = 32K
  EWRAM (rw) : ORIGIN = 0x02001000, LENGTH = 252K
}
SECTIONS {
  .rom : { KEEP(*(.gba_header)) KEEP(*(.text.boot)) *(.romsymbols) *(.rodata.str1.1) *(.romtext) . = ALIGN(4); } > ROM
  .iwram : AT(LOADADDR(.rom) + SIZEOF(.rom)) {
    __iwram_start = .; *(.text*) *(.rodata*) *(.data*) . = ALIGN(4); __iwram_end = .;
  } > IWRAM
  __iwram_load = LOADADDR(.iwram);
  .bss (NOLOAD) : {
    __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .;
  } > IWRAM
  .ewram_init : AT(LOADADDR(.iwram) + SIZEOF(.iwram)) {
    __ewram_init_start = .; *(.ewram_init) . = ALIGN(4); __ewram_init_end = .;
  } > EWRAM
  __ewram_init_load = LOADADDR(.ewram_init);
  .ewram (NOLOAD) : { *(.ewram) } > EWRAM
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) *(.note*) }
  ASSERT(__bss_end <= 0x03007000, "IWRAM leaves less than 4 KiB stack")
}
