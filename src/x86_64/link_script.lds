OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)

PHDRS
{
    text    PT_LOAD    FLAGS(0x05);
    rodata  PT_LOAD    FLAGS(0x04);
    data    PT_LOAD    FLAGS(0x06);
    dynamic PT_DYNAMIC FLAGS(0x06);
}

SECTIONS
{
    /* LLD before 9 rejects PC-relative references to absolute symbols, so what
       would be one, such as a size, is added to the address of .text, 0. */
    . = 0;

    .text : {
        picoefi_image_base = .;
        KEEP(*(.pe_header))

        . = ALIGN(0x1000);

        picoefi_text_start = .;
        *(.text .text.*)
    } :text

    . = ALIGN(0x1000);
    picoefi_text_end = .;
    picoefi_text_size = ADDR(.text) + (picoefi_text_end - picoefi_text_start);

    .rodata : {
        picoefi_reloc_start = .;
        *(.dummy_reloc)

        . = ALIGN(0x1000);
        picoefi_reloc_end = .;

        picoefi_rodata_start = .;
        *(.rodata .rodata.*)
    } :rodata
    picoefi_reloc_size = ADDR(.text) + (picoefi_reloc_end - picoefi_reloc_start);

    /* The dynamic tables and relocations of the PIE, which are only read. */
    .gnu.hash : {
        *(.gnu.hash)
    } :rodata

    .dynsym : {
        *(.dynsym)
    } :rodata

    .dynstr : {
        *(.dynstr)
    } :rodata

    /* Apart from .rela.dyn, and ahead of the pattern that would take it: GNU
       ld 2.27 and older subtract the size of its output section from
       DT_RELASZ. */
    .rela.plt : {
        *(.rela.plt)
    } :rodata

    .rela.dyn : {
        *(.rela.*)
    } :rodata

    .relr.dyn : {
        *(.relr.dyn)
    } :rodata

    /* A page even when empty, as some loaders refuse an empty section. Not
       with MAX or ?:, which gold miscomputes. */
    . = ALIGN(0x1000);
    . += (. == picoefi_rodata_start) * 0x1000;
    picoefi_rodata_end = .;
    picoefi_rodata_size = ADDR(.text) + (picoefi_rodata_end - picoefi_rodata_start);

    .dynamic : {
        picoefi_data_start = .;
        *(.dynamic)
    } :data :dynamic

    /* Ahead of .bss, which entry.S zeroes before relocating. */
    .got : {
        *(.got)
    } :data

    .got.plt : {
        *(.got.plt)
    } :data

    /* The global constructors, which the program calls itself, between the
       bounds that entry.S places first and last. Not named .init_array, as
       GNU ld warns when a section of that name is empty. GNU ld before 2.22
       and gold before 2.27 cannot sort them by priority, so they are sorted
       by name a width at a time, as Clang does not pad priorities. */
    .picoefi_init_array : {
        KEEP(*(.picoefi_init_array_start))
        KEEP(*(SORT(.init_array.?)))
        KEEP(*(SORT(.init_array.??)))
        KEEP(*(SORT(.init_array.???)))
        KEEP(*(SORT(.init_array.????)))
        KEEP(*(SORT(.init_array.?????)))
        KEEP(*(.init_array.*))
        KEEP(*(.init_array))
        KEEP(*(.picoefi_init_array_end))
    } :data

    /* The constructors Clang 10 and older emit for x86, which the program runs
       backwards: their names count down from 65535 by priority, so sorted by
       name they run in priority order. */
    .picoefi_ctors : {
        KEEP(*(.picoefi_ctors_start))
        KEEP(*(.ctors))
        KEEP(*(SORT(.ctors.*)))
        KEEP(*(.picoefi_ctors_end))
    } :data

    .data : {
        *(.data .data.*)
    } :data

    /* Pad the file to a page, after any orphans. A dot assignment alone
       writes nothing in GNU ld, and an input section draws orphans after it
       in LLD. */
    .pad : {
        BYTE(0)
        . = ALIGN(0x1000);
        picoefi_data_rawend = .;
    } :data
    picoefi_data_rawsize = ADDR(.text) + (picoefi_data_rawend - picoefi_data_start);
    picoefi_initialized_data_size = ADDR(.text) +
        (picoefi_reloc_end - picoefi_reloc_start) +
        (picoefi_rodata_end - picoefi_rodata_start) +
        (picoefi_data_rawend - picoefi_data_start);

    /* .bss must come last: nothing with file contents may follow it. */
    .bss : {
        picoefi_bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
    } :data

    /* Anything between the padding and .bss would be left out of the file. */
    ASSERT(picoefi_bss_start == picoefi_data_rawend,
        ".bss does not follow the padding")

    picoefi_bss_end = ADDR(.text) + (ALIGN(0x1000) - picoefi_image_base);
    picoefi_bss_size = ADDR(.text) + (picoefi_bss_end - picoefi_bss_start);

    picoefi_data_end = ADDR(.text) + (ALIGN(0x1000) - picoefi_image_base);
    picoefi_data_size = ADDR(.text) + (picoefi_data_end - picoefi_data_start);

    picoefi_image_end = ADDR(.text) + (ALIGN(0x1000) - picoefi_image_base);
    picoefi_image_size = ADDR(.text) + (picoefi_image_end - picoefi_image_base);

    /DISCARD/ : {
        *(.eh_frame*)
        *(.note .note.*)
        *(.interp)
    }
}
