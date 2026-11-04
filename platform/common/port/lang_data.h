/* lang_data.h — API de la couche langues (B2b, docs/arch/06 §5.2).
 *
 * Un pack de langue = les fichiers de build/lang_packs/<lang>/ (chemins
 * décomp), chargés au boot depuis romfs:/<lang>/ dans des buffers RAM.
 * Sans pack (ou en cas d'erreur de chargement), les buffers gardent une
 * copie des données anglaises embarquées = comportement actuel inchangé.
 *
 * La redirection des symboles du jeu vers les buffers vit dans
 * lang_data_redirect.h (inclus en tête des fichiers consommateurs via
 * patches.json). Ce fichier-ci n'expose que le chargeur.
 */
#ifndef PORT_LANG_DATA_H
#define PORT_LANG_DATA_H

/* Index de pack : ordre EU (eu_regions.toml, banques = en,fr,de,it,es). */
#define LANG_EN 0
#define LANG_FR 1
#define LANG_DE 2
#define LANG_IT 3
#define LANG_ES 4
#define LANG_COUNT 5

/* Remplit les buffers depuis le pack `lang_index` (0..LANG_COUNT-1) ;
 * repli anglais complet si le pack est absent ou invalide (06 §5.1 :
 * un pack est atomique — jamais partiellement appliqué).
 * LANG_EN = aucun pack lu (la décompilation US prime : repli natif).
 * À appeler au boot, avant tout usage des données ; pas de hot-swap.
 * Renvoie l'index de langue effectivement appliqué. */
int Port_LangDataLoad(int lang_index);

/* Langue système 3DS (valeurs CFG_LANGUAGE_*) -> index de pack.
 * Langue non couverte (JP, ZH, ...) -> LANG_EN. */
int Port_LangIndexFromSystem(int cfg_language);

#endif /* PORT_LANG_DATA_H */
