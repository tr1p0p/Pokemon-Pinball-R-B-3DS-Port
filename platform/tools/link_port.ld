/*
 * Linker script for the native 3DS/DS port.
 *
 * Counterparts of the decomp's script (ld_script.txt):
 *   - no dedicated EWRAM / BSS / IWRAM sections: the port has no GBA
 *     memory banks, all variables live in normal RAM;
 *   - the GBA ROM is not executed: we only place DATA in
 *     Flash (the re-assembled assets) and CODE in Flash too;
 *   - no GBA crt0: the entry point is the `main` function of the
 *     3DS/DS runtime (platform/3ds/source/main_3ds.c).
 *
 * The .s files from the decomp (data/rom_1.s, data/rom_2.s,
 * data/sound_data.s) use `.incbin` and ARM directives. They are
 * assembled separately and then linked here.
 */

OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(main)

MEMORY
{
    /* 3DS Flash: the code + the data (assets) fit comfortably. */
    FLASH (rx)  : ORIGIN = 0x00100000, LENGTH = 16M
    /* The application's main RAM. */
    RAM   (rwx) : ORIGIN = 0x08000000, LENGTH = 40M
}

SECTIONS
{
    . = ORIGIN(FLASH);

    .text : ALIGN(4)
    {
        KEEP(*(.text.main))
        *(.text)
        *(.text.*)
        . = ALIGN(4);
    } > FLASH

    .rodata : ALIGN(4)
    {
        *(.rodata)
        *(.rodata.*)
        . = ALIGN(4);
    } > FLASH

    /* Data re-assembled from the decomp's .incbin directives. */
    .incbin_data : ALIGN(4)
    {
        *(.incbin_data)
        *(.incbin_data.*)
        . = ALIGN(4);
    } > FLASH

    .ARM.extab : ALIGN(4) { *(.ARM.extab* .gnu.linkonce.armextab.*) } > FLASH
    .ARM.exidx : ALIGN(4) { *(.ARM.exidx* .gnu.linkonce.armexidx.*) } > FLASH

    .data : ALIGN(4)
    {
        *(.data)
        *(.data.*)
        . = ALIGN(4);
    } > RAM AT> FLASH

    /* The decomp's « EWRAM » and « IWRAM » variables are neutralized
     * by the gba_c_defines.h overlay (EWRAM_DATA/IWRAM_DATA are
     * no-ops): they therefore land in .bss or .data like the others.
     * We still keep a dedicated section for any that might have
     * survived, so as not to lose them silently. */
    .ewram_data : ALIGN(4)
    {
        *(.ewram_data)
        *(.ewram_data.*)
        . = ALIGN(4);
    } > RAM

    .iwram_data : ALIGN(4)
    {
        *(.iwram_data)
        *(.iwram_data.*)
        . = ALIGN(4);
    } > RAM

    .bss : ALIGN(4)
    {
        *(.bss)
        *(.bss.*)
        *(COMMON)
        . = ALIGN(4);
    } > RAM

    . = ALIGN(8);
    __bss_end__ = .;

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.ARM.attributes)
    }
}

/* m4a parameters (cf. ld_script.txt:149-150 of the decomp, the
 * « m4a parameters » block): absolute symbols whose address IS the value.
 * m4a.c casts the array name to an integer:
 *     ((u16)gNumMusicPlayers) -> 4  music players
 *     ((u32)gMaxLines)        -> 60 mix lines per VBlank
 * Do not redefine these symbols as data (audio_stubs.c):
 * multiply-defined symbol + (u16)&data != value. */
gMaxLines = 0x3C;
gNumMusicPlayers = 0x4;
