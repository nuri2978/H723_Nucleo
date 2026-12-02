/* ===========================================================================
 * Örnek uygulama linker script'i (STM32H723, bootloader arkasında)
 *
 * Flash: PORT_APP_BASE = 0x08040000, 384 KB. Vektör tablosu başta, uygulama
 * başlığı (app_header_t) 0x400 ofsetinde: bootloader bunu doğrular.
 * RAM: DTCM (128 KB). SRAM4'ün başı (0x38000000) bootloader ile ortak istek
 * kelimesidir; uygulama bu alana yalnızca BOOT_FLAG üzerinden dokunur.
 * ===========================================================================*/
ENTRY(Reset_Handler)

MEMORY
{
  FLASH (rx) : ORIGIN = 0x08040000, LENGTH = 384K
  DTCM  (rw) : ORIGIN = 0x20000000, LENGTH = 128K
}

_estack = ORIGIN(DTCM) + LENGTH(DTCM);

SECTIONS
{
  .isr_vector :
  {
    KEEP(*(.isr_vector))
    ASSERT(. <= ORIGIN(FLASH) + 0x400, "Vektör tablosu 0x400'ü aşıyor");
    . = ORIGIN(FLASH) + 0x400;
    KEEP(*(.app_header))
    . = ALIGN(4);
  } >FLASH

  .text :
  {
    *(.text) *(.text*)
    KEEP(*(.init)) KEEP(*(.fini))
    *(.rodata) *(.rodata*)
    . = ALIGN(4);
  } >FLASH

  .ARM.exidx : { *(.ARM.exidx*) } >FLASH
  .preinit_array : { PROVIDE_HIDDEN(__preinit_array_start = .); KEEP(*(.preinit_array*)) PROVIDE_HIDDEN(__preinit_array_end = .); } >FLASH
  .init_array    : { PROVIDE_HIDDEN(__init_array_start = .); KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array*)) PROVIDE_HIDDEN(__init_array_end = .); } >FLASH
  .fini_array    : { PROVIDE_HIDDEN(__fini_array_start = .); KEEP(*(.fini_array*)) PROVIDE_HIDDEN(__fini_array_end = .); } >FLASH

  _sidata = LOADADDR(.data);
  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data) *(.data*)
    . = ALIGN(4);
    _edata = .;
  } >DTCM AT>FLASH

  .bss :
  {
    . = ALIGN(4);
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss) *(.bss*) *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
    PROVIDE(end = .);
  } >DTCM

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
