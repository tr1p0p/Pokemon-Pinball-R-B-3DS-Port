# Feuille de route 1.x — tests, entrées et présentation

*Ouverte le 2026-12-01 à la v1.0.0. La version 1.0 est terminée ; tout ce qui
suit est prospectif. Les tailles sont des estimations grossières en sessions de
développement, pas des promesses de livraison. Miroir anglais :
[`doc_eng/ROADMAP-1x.md`](doc_eng/ROADMAP-1x.md).*

Contexte historique : `arch/11-roadmap-beta.md` (lanes bêta D→R7, terminées
jusqu'à 1.0). Suivi des bugs : `TODO.md`.

## 1. Tests / QA

**Quoi.** Une matrice d'appareils reproductible — O3DS et N3DS, les deux
écrans, Ruby et Sapphire, `BASE=eu` et `BASE=us`, plus la lane mod. Cas de
sauvegarde aller-retour et de corruption (`.sav` absente, de mauvais format ou
écriture interrompue). Stabilité sur longue session et contrôles de régression
de perf (`gPortGpuDrops`, sondes perf existantes, harnais LOTUS).

**Pourquoi.** Le runtime est assez stable pour être verrouillé avec des preuves ;
les cas limites d'appareil et de sauvegarde sont là qu'un port de fan casse
après la publication.

**Taille.** ~2–4 sessions. **Dépend de :** rien — commencer ici.

## 2. Meilleur gyro

**Quoi.** Affiner le mapping inclination/nudge, la calibration, ainsi qu'une
option de sensibilité/désactivation ; gérer les spécificités du gyro HID 3DS
(capteur N3DS uniquement, orientation, dérive) tout en gardant l'équivalence du
fallback vanilla `SELECT + direction`.

**Pourquoi.** Le gyro existe dans les options mais reste grossier ; la sensation
de nudge et la calibration décident de son utilisabilité sur vrai matériel.

**Taille.** ~1–2 sessions. **Dépend de :** point 1 pour le retour sur appareil.

## 3. Vrai mode écran étiré

**Quoi.** Polir la base `view` actuelle en un véritable mode étiré, distinct du
pixel-perfect. Aucune régression flou/couture fractionnaire ; valider sur les
LCD O3DS/N3DS, pas seulement en émulation.

**Pourquoi.** Les modes actuels sont utilisables mais le chemin étiré garde des
artefacts d'échelle ; les joueurs attendent une option plein écran propre.

**Taille.** ~1–2 sessions. **Dépend de :** point 1 ; couches rendu/présentation
(`arch/04-rendu-presentation.md`).

## 4. Écran 3D sur l'écran du haut — exploratoire

**Quoi.** Étudier une sortie stéréoscopique de l'écran du haut (parallaxe entre
deux vues rendues), avec un petit prototype jetable et une note go/no-go.

**Pourquoi.** Faisabilité uniquement — **hors périmètre engagé** pour 1.x.

**Taille.** ~1 session d'étude. **Dépend de :** base du point 3. Aucune promesse
de livraison.

## 5. Build DS / DSi — faisabilité uniquement

**Quoi.** Étudier les limites matérielles (mémoire, CPU, slots), les différences
de double écran et ce que la couche port exigerait ; livrer un verdict écrit,
pas un build.

**Pourquoi.** Sujet fréquemment posé, mais hors périmètre de ce port d'abord
3DS ; une réponse écrite évite de rouvrir indéfiniment le sujet.

**Taille.** ~½–1 session. **Dépend de :** rien. Non planifié.
