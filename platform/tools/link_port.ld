/*
 * Script de liaison du port natif 3DS/DS.
 *
 * Contreparties du script du décomp (ld_script.txt) :
 *   - plus de sections EWRAM / BSS / IWRAM dédiées : le port n'a pas de
 *     bankes de mémoire GBA, toutes les variables vivent en RAM normale ;
 *   - la ROM GBA n'est pas exécutée : on ne place que des DONNÉES dans
 *     la Flash (les assets ré-assemblés) et du CODE dans la Flash aussi ;
 *   - pas de crt0 GBA : le point d'entrée est la fonction `main` du
 *     runtime 3DS/DS (platform/3ds/source/main_3ds.c).
 *
 * Les fichiers .s issus du décomp (data/rom_1.s, data/rom_2.s,
 * data/sound_data.s) utilisent `.incbin` et des directives ARM. Ils sont
 * assemblés séparément puis linked ici.
 */

OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(main)

MEMORY
{
    /* Flash 3DS : le code + les données (assets) tiennent largement. */
    FLASH (rx)  : ORIGIN = 0x00100000, LENGTH = 16M
    /* RAM principale de l'application. */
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

    /* Données ré-assemblées depuis les .incbin du décomp. */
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

    /* Les variables « EWRAM » et « IWRAM » du décomp sont neutralisées
     * par la surcouche gba_c_defines.h (EWRAM_DATA/IWRAM_DATA sont des
     * no-ops) : elles atterrissent donc en .bss ou .data comme les autres.
     * On garde malgré tout une section dédiée pour celles qui auraient
     * survécu, afin de ne pas les perdre silencieusement. */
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

/* Paramètres m4a (cf. ld_script.txt:149-150 du décomp, bloc
 * « m4a parameters ») : symboles ABSOLUS dont l'adresse EST la valeur.
 * m4a.c caste le nom de tableau en entier :
 *     ((u16)gNumMusicPlayers) -> 4  lecteurs de musique
 *     ((u32)gMaxLines)        -> 60 lignes de mixage / VBlank
 * Ne pas redéfinir ces symboles comme données (audio_stubs.c) :
 * symbole multiplié défini + (u16)&données != valeur. */
gMaxLines = 0x3C;
gNumMusicPlayers = 0x4;
