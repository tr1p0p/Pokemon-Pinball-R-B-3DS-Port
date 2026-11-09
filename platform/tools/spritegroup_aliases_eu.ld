/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Alias gMain_spriteGroups* — fichier de liaison COMPLÉMENTAIRE.
 *
 * Ce script est passé AU-DELA du script standard de devkitPro
 * (3dsx.ld, imposé par -specs=3dsx.specs) :
 *
 *     arm-none-eabi-gcc ... -specs=3dsx.specs \
 *         -T platform/tools/spritegroup_aliases.ld ...
 *
 * GNU ld accepte plusieurs scripts -T : ils sont traités dans l'ordre.
 * Le premier (3dsx.ld) définit les SECTIONS et le point d'entrée ;
 * celui-ci ne contient que des affectations de symboles, ce qui est
 * permis (un symbole défini hors de toute section devient absolu).
 *
 * POURQUOI
 * --------
 * Sur GBA, le script de liaison du décompilation (sym_ewram.ld, produit
 * par ramscrgen) définit 62 symboles gMain_spriteGroups* à des adresses
 * EWRAM fixes.
 *
 * gMain_spriteGroups vaut &gMain.spriteGroups[0] : le champ
 * spriteGroups commence à l'offset 0x2F8 de struct Main, et chaque
 * struct SpriteGroup fait 0xB8 octets (en-tête de 8 octets + 22
 * entrées OamDataSimple de 8 octets).
 *
 * Ces alias sont utilisés :
 *   - par data/rom_2.s, via la macro `spriteGroupAddrs`
 *     (asm/macros/sprite_oam.inc), qui écrit
 *     `gMain_spriteGroups + (idx * 0xB8)` dans la table
 *     gMainFieldSpriteGroups ;
 *   - par src/options.c (`extern struct SpriteGroup gMain_spriteGroups_10;`).
 *
 * On ne peut pas les définir en C : gMain est un membre de struct Main,
 * dont l'adresse n'est connue qu'à l'édition de liens — et le code
 * assembleur a besoin de la VALEUR de l'alias (une adresse), pas de
 * l'adresse d'une variable C qui la contiendrait.
 *
 * Deux alias particuliers :
 *   - gMain_spriteGroups_52_oam et gMain_spriteGroups_65_oam pointent
 *     sur le tableau `oam` du groupe (offset +0x8 dans le groupe), et
 *     non sur le début du groupe. Dans le script du décompilation,
 *     gMain_spriteGroups_52 fait 0x8 puis gMain_spriteGroups_52_oam
 *     fait 0xB0 : ce sont bien deux blocs distincts.
 *
 * Ce fichier est GÉNÉRÉ par platform/tools/gen_spritegroup_aliases.py,
 * qui vérifie la table d'offsets du décompilation (include/main.h) et la
 * recoupe avec sym_ewram.txt. Ne pas modifier à la main.
 */

/* Variante BASE EU (S3, 2026-11-09) : struct SaveData EU
 * ajoute `u8 language` (+4 octets) → spriteGroups à 0x2FC.
 * MÊME principe, offset EU — généré par --base eu. */

gMain_spriteGroups       = gMain + 0x2FC;
gMain_spriteGroups_1      = gMain + 0x3B4;
gMain_spriteGroups_2      = gMain + 0x46C;
gMain_spriteGroups_3      = gMain + 0x524;
gMain_spriteGroups_4      = gMain + 0x5DC;
gMain_spriteGroups_5      = gMain + 0x694;
gMain_spriteGroups_6      = gMain + 0x74C;
gMain_spriteGroups_7      = gMain + 0x804;
gMain_spriteGroups_8      = gMain + 0x8BC;
gMain_spriteGroups_9      = gMain + 0x974;
gMain_spriteGroups_10     = gMain + 0xA2C;
gMain_spriteGroups_11     = gMain + 0xAE4;
gMain_spriteGroups_12     = gMain + 0xB9C;
gMain_spriteGroups_13     = gMain + 0xC54;
gMain_spriteGroups_14     = gMain + 0xD0C;
gMain_spriteGroups_15     = gMain + 0xDC4;
gMain_spriteGroups_16     = gMain + 0xE7C;
gMain_spriteGroups_17     = gMain + 0xF34;
gMain_spriteGroups_18     = gMain + 0xFEC;
gMain_spriteGroups_19     = gMain + 0x10A4;
gMain_spriteGroups_20     = gMain + 0x115C;
gMain_spriteGroups_21     = gMain + 0x1214;
gMain_spriteGroups_22     = gMain + 0x12CC;
gMain_spriteGroups_23     = gMain + 0x1384;
gMain_spriteGroups_24     = gMain + 0x143C;
gMain_spriteGroups_25     = gMain + 0x14F4;
gMain_spriteGroups_26     = gMain + 0x15AC;
gMain_spriteGroups_28     = gMain + 0x171C;
gMain_spriteGroups_29     = gMain + 0x17D4;
gMain_spriteGroups_30     = gMain + 0x188C;
gMain_spriteGroups_31     = gMain + 0x1944;
gMain_spriteGroups_32     = gMain + 0x19FC;
gMain_spriteGroups_34     = gMain + 0x1B6C;
gMain_spriteGroups_36     = gMain + 0x1CDC;
gMain_spriteGroups_40     = gMain + 0x1FBC;
gMain_spriteGroups_43     = gMain + 0x21E4;
gMain_spriteGroups_45     = gMain + 0x2354;
gMain_spriteGroups_47     = gMain + 0x24C4;
gMain_spriteGroups_48     = gMain + 0x257C;
gMain_spriteGroups_51     = gMain + 0x27A4;
gMain_spriteGroups_52     = gMain + 0x285C;
gMain_spriteGroups_53     = gMain + 0x2914;
gMain_spriteGroups_57     = gMain + 0x2BF4;
gMain_spriteGroups_58     = gMain + 0x2CAC;
gMain_spriteGroups_59     = gMain + 0x2D64;
gMain_spriteGroups_60     = gMain + 0x2E1C;
gMain_spriteGroups_61     = gMain + 0x2ED4;
gMain_spriteGroups_62     = gMain + 0x2F8C;
gMain_spriteGroups_63     = gMain + 0x3044;
gMain_spriteGroups_64     = gMain + 0x30FC;
gMain_spriteGroups_65     = gMain + 0x31B4;
gMain_spriteGroups_66     = gMain + 0x326C;
gMain_spriteGroups_68     = gMain + 0x33DC;
gMain_spriteGroups_69     = gMain + 0x3494;
gMain_spriteGroups_70     = gMain + 0x354C;
gMain_spriteGroups_71     = gMain + 0x3604;
gMain_spriteGroups_75     = gMain + 0x38E4;
gMain_spriteGroups_76     = gMain + 0x399C;
gMain_spriteGroups_78     = gMain + 0x3B0C;
gMain_spriteGroups_82     = gMain + 0x3DEC;
gMain_spriteGroups_52_oam = gMain + 0x2864;
gMain_spriteGroups_65_oam = gMain + 0x31BC;
