# FreeTable3D 0.1.9

## Nouveautés
- **Centrage sur le plateau** : un cube, un cylindre ou une sphère créé est centré sur la table et posé dessus (case « Centrer sur le plateau » du dialogue de création, mémorisée ; décochée, la position saisie est respectée).
- **Import STEP centré** : l'ensemble importé arrive au centre de la table, posé dessus, positions relatives conservées.
- **Écran de démarrage** : logo aux coins arrondis affiché 2 s au lancement.

## Interne
- Calcul du centrage déplacé dans le noyau (`translationVersPlateau`).
- 4 nouveaux tests automatiques (22 au total) : centrage, groupe, aller-retour STEP, import de plusieurs pièces.
