/* ===========================================================================
 * STM32H723ZG bootloader linker script'i
 *
 * Flash: 0x08000000, 256 KB (sektör 0-1). Uygulama ve depolama alanları
 * port_config.h'te (PORT_APP_BASE, PORT_STORAGE_BASE).
 *
 * Bellek kullanımı:
 *   ITCM  64 KB  : Flash silme/yazma sırasında çalışması gereken kod (.itcm_text)
 *   DTCM 128 KB  : Ana stack (MSP), FreeRTOS heap (task stack'leri), RAM vektör tablosu
 *   AXI  320 KB  : .data/.bss, newlib heap (Lua)
 *   SRAM4 16 KB  : boot isteği + hata kaydı (sistem reset'inde korunur)
 * ===========================================================================*/
ENTRY(Reset_Handler)

_Min_Stack_Size = 0x1000;   /* ISR'lar ve main() öncesi için MSP */
_Min_Heap_Size  = 0x20000;  /* newlib malloc: Lua script heap'i (128 KB) */

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 256K
  ITCM  (xrw) : ORIGIN = 0x00000000, LENGTH = 64K
  DTCM  (rw)  : ORIGIN = 0x20000000, LENGTH = 128K
  AXI   (rw)  : ORIGIN = 0x24000000, LENGTH = 320K
  SRAM4 (rw)  : ORIGIN = 0x38000000, LENGTH = 16K
}

_estack = ORIGIN(DTCM) + LENGTH(DTCM);

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(4);
    __flash_vectors = .;
    KEEP(*(.isr_vector))
    . = ALIGN(4);
  } >FLASH

  .text :
  {
    . = ALIGN(4);
    *(.text) *(.text*)
    *(.glue_7) *(.glue_7t)
    *(.eh_frame)
    KEEP(*(.init))
    KEEP(*(.fini))
    . = ALIGN(4);
    _etext = .;
  } >FLASH

  .rodata :
  {
    . = ALIGN(4);
    *(.rodata) *(.rodata*)
    . = ALIGN(4);
  } >FLASH

  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >FLASH
  .ARM : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } >FLASH

  .preinit_array : { PROVIDE_HIDDEN(__preinit_array_start = .); KEEP(*(.preinit_array*)) PROVIDE_HIDDEN(__preinit_array_end = .); } >FLASH
  .init_array    : { PROVIDE_HIDDEN(__init_array_start = .); KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array*)) PROVIDE_HIDDEN(__init_array_end = .); } >FLASH
  .fini_array    : { PROVIDE_HIDDEN(__fini_array_start = .); KEEP(*(SORT(.fini_array.*))) KEEP(*(.fini_array*)) PROVIDE_HIDDEN(__fini_array_end = .); } >FLASH

  /* ITCM'de çalışan kod: flash'ta saklanır, açılışta section_init() kopyalar */
  .itcm_text :
  {
    . = ALIGN(8);
    _sitcm = .;
    LONG(0) LONG(0)          /* 0x00000000'da fonksiyon olmasın (NULL) */
    *(.itcm_text) *(.itcm_text*)
    . = ALIGN(8);
    _eitcm = .;
  } >ITCM AT>FLASH
  _siitcm = LOADADDR(.itcm_text);

  /* DTCM: RAM vektör tablosu (VTOR 1 KB hizalı), sıfırlanan değişkenler, MSP */
  .dtcm_bss (NOLOAD) :
  {
    . = ALIGN(1024);
    *(.ram_vectors)
    . = ALIGN(8);
    _sdtcm_bss = .;
    *(.dtcm_bss) *(.dtcm_bss*)
    . = ALIGN(8);
    _edtcm_bss = .;
  } >DTCM

  ._msp_stack (NOLOAD) :
  {
    . = ALIGN(8);
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >DTCM

  /* AXI SRAM: başlangıç değerli veriler */
  _sidata = LOADADDR(.data);
  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data) *(.data*)
    *(.RamFunc) *(.RamFunc*)
    . = ALIGN(4);
    _edata = .;
  } >AXI AT>FLASH

  .bss :
  {
    . = ALIGN(4);
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss) *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } >AXI

  ._user_heap (NOLOAD) :
  {
    . = ALIGN(8);
    PROVIDE(end = .);
    PROVIDE(_end = .);
    . = . + _Min_Heap_Size;
    . = ALIGN(8);
    _heap_limit = .;
  } >AXI

  /* SRAM4: boot isteği (core/boot/app_header.h, PORT_BOOT_FLAG_ADDR = 0x38000000)
   * ve hata kaydı (core/cortexm/crash.c). İkisi de reset'te korunur. */
  .boot_flag (NOLOAD) :
  {
    . = . + 16;
    . = ALIGN(16);
    *(.crash_rec)
  } >SRAM4

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
