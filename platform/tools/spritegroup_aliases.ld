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

gMain_spriteGroups       = gMain + 0x2F8;
gMain_spriteGroups_1      = gMain + 0x3B0;
gMain_spriteGroups_2      = gMain + 0x468;
gMain_spriteGroups_3      = gMain + 0x520;
gMain_spriteGroups_4      = gMain + 0x5D8;
gMain_spriteGroups_5      = gMain + 0x690;
gMain_spriteGroups_6      = gMain + 0x748;
gMain_spriteGroups_7      = gMain + 0x800;
gMain_spriteGroups_8      = gMain + 0x8B8;
gMain_spriteGroups_9      = gMain + 0x970;
gMain_spriteGroups_10     = gMain + 0xA28;
gMain_spriteGroups_11     = gMain + 0xAE0;
gMain_spriteGroups_12     = gMain + 0xB98;
gMain_spriteGroups_13     = gMain + 0xC50;
gMain_spriteGroups_14     = gMain + 0xD08;
gMain_spriteGroups_15     = gMain + 0xDC0;
gMain_spriteGroups_16     = gMain + 0xE78;
gMain_spriteGroups_17     = gMain + 0xF30;
gMain_spriteGroups_18     = gMain + 0xFE8;
gMain_spriteGroups_19     = gMain + 0x10A0;
gMain_spriteGroups_20     = gMain + 0x1158;
gMain_spriteGroups_21     = gMain + 0x1210;
gMain_spriteGroups_22     = gMain + 0x12C8;
gMain_spriteGroups_23     = gMain + 0x1380;
gMain_spriteGroups_24     = gMain + 0x1438;
gMain_spriteGroups_25     = gMain + 0x14F0;
gMain_spriteGroups_26     = gMain + 0x15A8;
gMain_spriteGroups_28     = gMain + 0x1718;
gMain_spriteGroups_29     = gMain + 0x17D0;
gMain_spriteGroups_30     = gMain + 0x1888;
gMain_spriteGroups_31     = gMain + 0x1940;
gMain_spriteGroups_32     = gMain + 0x19F8;
gMain_spriteGroups_34     = gMain + 0x1B68;
gMain_spriteGroups_36     = gMain + 0x1CD8;
gMain_spriteGroups_40     = gMain + 0x1FB8;
gMain_spriteGroups_43     = gMain + 0x21E0;
gMain_spriteGroups_45     = gMain + 0x2350;
gMain_spriteGroups_47     = gMain + 0x24C0;
gMain_spriteGroups_48     = gMain + 0x2578;
gMain_spriteGroups_51     = gMain + 0x27A0;
gMain_spriteGroups_52     = gMain + 0x2858;
gMain_spriteGroups_53     = gMain + 0x2910;
gMain_spriteGroups_57     = gMain + 0x2BF0;
gMain_spriteGroups_58     = gMain + 0x2CA8;
gMain_spriteGroups_59     = gMain + 0x2D60;
gMain_spriteGroups_60     = gMain + 0x2E18;
gMain_spriteGroups_61     = gMain + 0x2ED0;
gMain_spriteGroups_62     = gMain + 0x2F88;
gMain_spriteGroups_63     = gMain + 0x3040;
gMain_spriteGroups_64     = gMain + 0x30F8;
gMain_spriteGroups_65     = gMain + 0x31B0;
gMain_spriteGroups_66     = gMain + 0x3268;
gMain_spriteGroups_68     = gMain + 0x33D8;
gMain_spriteGroups_69     = gMain + 0x3490;
gMain_spriteGroups_70     = gMain + 0x3548;
gMain_spriteGroups_71     = gMain + 0x3600;
gMain_spriteGroups_75     = gMain + 0x38E0;
gMain_spriteGroups_76     = gMain + 0x3998;
gMain_spriteGroups_78     = gMain + 0x3B08;
gMain_spriteGroups_82     = gMain + 0x3DE8;
gMain_spriteGroups_52_oam = gMain + 0x2860;
gMain_spriteGroups_65_oam = gMain + 0x31B8;
