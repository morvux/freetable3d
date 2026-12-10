# FreeTable3D 0.2.0

## Nouveautés
- **Centrage sur le plateau** : un cube, un cylindre ou une sphère créé est centré sur la table et posé dessus (case « Centrer sur le plateau » du dialogue de création, mémorisée ; décochée, la position saisie est respectée).
- **Import STEP centré** : l'ensemble importé arrive au centre de la table, posé dessus, positions relatives conservées.
- **Écran de démarrage** : logo aux coins arrondis affiché 2 s au lancement, avec la mention discrète « Powered for LINUX ».

## Interne
- Calcul du centrage déplacé dans le noyau (`translationVersPlateau`).
- 22 tests automatiques du noyau (centrage, groupe de pièces, aller-retour STEP, import de plusieurs pièces).
