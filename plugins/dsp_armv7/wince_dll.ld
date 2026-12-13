/*
 * wince_dll.ld -- Minimal PE DLL linker script for CeGCC on WM 6.1 / 6.5.
 * Merges .edata into .rdata and .bss into .data (matching VS2008 PE layout)
 * so WM 6.1/6.5 Slot-60/61 loader accepts the DLL cleanly without LoadModuleLow.
 */
OUTPUT_FORMAT(pei-arm-wince-little)
SECTIONS
{
  . = SIZEOF_HEADERS;
  . = ALIGN(__section_alignment__);

  .text __image_base__ + ( __section_alignment__ < 0x1000 ? . : __section_alignment__ ) :
  {
    *(.text)
    *(.text.*)
    *(.glue_7t)
    *(.glue_7)
    *(.rdata_runtime_pseudo_reloc)
  }

  .rdata BLOCK(__section_alignment__) :
  {
    *(.rdata)
    *(.rdata.*)
    *(.rodata)
    *(.rodata.*)
  }

  .edata BLOCK(__section_alignment__) :
  {
    *(.edata)
  }

  .data BLOCK(__section_alignment__) :
  {
    *(.data)
    *(.data.*)
    *(.bss)
    *(.bss.*)
    *(COMMON)
  }

  .reloc BLOCK(__section_alignment__) :
  {
    *(.reloc)
  }

  /DISCARD/ :
  {
    *(.idata*)
    *(.drectve)
    *(.comment)
    *(.ARM.attributes)
  }
}
