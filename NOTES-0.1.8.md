# FreeTable3D 0.1.8

## Nouveautés
- **Étirement des faces en temps réel** : aperçu instantané pendant le geste, calcul de la vraie pièce à la pause, résultat nettoyé au relâchement. Mesure entre deux points suivie sans scintillement ni latence.
- **Bulle « Calcul en cours… »** au centre de la vue 3D quand un calcul dure.
- **Nom du fichier** ouvert ou importé affiché dans la barre de titre.
- **Fusion automatique des arêtes** contiguës et des faces coplanaires, désormais *locale* (seule la zone modifiée est nettoyée) : beaucoup plus rapide sur les pièces complexes.
- **Aimantation du polygone** améliorée : sommets existants, fermeture sur le 1er sommet, alignements en X/Y, angles ronds, parallèle/perpendiculaire au côté précédent, guides visuels.
- **Info-bulle de dimensions** déplacée pour ne jamais recouvrir la mesure.
- **Booléennes et extrusions annulables** (touche Échap) avec interface qui reste réactive.

## Corrections
- Plantage après import STEP, étirement de plusieurs faces puis extrusion négative.
- Gel du logiciel sur certaines pièces (nettoyage des faces non interruptible).
- Windows : pile de 32 Mo (plantages sur pièces complexes), faute mémoire d'OpenCascade contenue sans fermer le logiciel, rapport de plantage dans `%TEMP%\freetable3d.log`.

## Interne
- `ViewerWidget.cpp` découpé en quatre fichiers (cœur, étirement, esquisse, mesure).
- Tests automatiques du noyau : `cmake -B build-tests -DFREETABLE3D_TESTS=ON`.
