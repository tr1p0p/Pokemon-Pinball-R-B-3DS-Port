/* lang_data.h — API of the language layer (B2b, docs/arch/06 §5.2).
 *
 * A language pack = the files of build/lang_packs/<lang>/ (decomp
 * paths), loaded at boot from romfs:/<lang>/ into RAM buffers.
 * Without a pack (or in case of a load error), the buffers keep a
 * copy of the embedded English data = current behavior unchanged.
 *
 * The redirection of the game symbols toward the buffers lives in
 * lang_data_redirect.h (included at the top of the consumer files via
 * patches.json). This file only exposes the loader.
 */
#ifndef PORT_LANG_DATA_H
#define PORT_LANG_DATA_H

/* Pack index: EU order (eu_regions.toml, banks = en,fr,de,it,es). */
#define LANG_EN 0
#define LANG_FR 1
#define LANG_DE 2
#define LANG_IT 3
#define LANG_ES 4
#define LANG_COUNT 5

/* Fills the buffers from the pack `lang_index` (0..LANG_COUNT-1) ;
 * complete English fallback if the pack is absent or invalid (06 §5.1 :
 * a pack is atomic — never partially applied).
 * LANG_EN = no pack read (the US decompilation wins: native fallback).
 * To call at boot, before any use of the data ; no hot-swap.
 * Returns the language index actually applied. */
int Port_LangDataLoad(int lang_index);

/* 3DS system language (CFG_LANGUAGE_* values) -> pack index.
 * Language not covered (JP, ZH, ...) -> LANG_EN. */
int Port_LangIndexFromSystem(int cfg_language);

#endif /* PORT_LANG_DATA_H */
