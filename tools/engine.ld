SECTIONS {
 .text 0 : { *(.text .text.*) }
 .rodata 0 (READONLY) : { *(.rodata .rodata.*) . = ALIGN(4); ag_init = .; KEEP(*(.init_array*)) ag_end = .; }
 .data 0 : { ag_data = .; *(.data .data.*) ag_data_end = .; }
 .bss 0 : { ag_bss = .; *(.bss .bss.* COMMON) ag_bss_end = .; }
 /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .comment .note.* .gnu.attributes) }
}
