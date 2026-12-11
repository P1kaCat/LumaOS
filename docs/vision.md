# Vision LumaOS

## Mission

Faire tourner les jeux PC modernes, notamment les AAA, avec le moins d'overhead système possible tout en offrant une expérience utilisateur extrêmement simple.

## Principes

1. **Console, pas bureautique.** LumaOS ne remplace pas Windows. Il démarre directement sur une interface console.
2. **Minimalisme.** Pas de services inutiles. Chaque composant doit justifier son existence par rapport au gaming.
3. **Identité propre.** L'interface s'inspire de consoles comme la 3DS/Switch mais a sa propre identité audiovisuelle.
4. **Commencer petit.** D'abord QEMU et du hardware virtuel. Le hardware réel viendra progressivement.

## Interface

- Bibliothèque de jeux
- Jeux récemment utilisés
- Launcher
- Paramètres
- Store éventuel
- Gestion du compte
- Gestion des périphériques
- Informations système
- Game Mode

## Ambiance audiovisuelle

- Musique d'ambiance par menu
- Sons de navigation
- Sons au lancement de jeu
- Animations de transition
- Effets visuels légers
- Thèmes

## Objectif gaming

Compatibilité et performances proches des plateformes existantes tout en supprimant l'overhead inutile. À terme : optimisation CPU, RAM, latence, démarrage, priorité aux jeux.

## Le problème des drivers

Le support GPU (notamment NVIDIA RTX) est une étape avancée. Ne pas partir du principe qu'on écrit un driver NVIDIA complet immédiatement. Commencer sur QEMU, framebuffer, GPU virtuel.

## Ambition graphique à long terme

Cette section décrit un objectif. Aucun de ces éléments n'est implémenté aujourd'hui, et elle ne change le statut d'aucune fonctionnalité ni d'aucune phase de la [roadmap](../ROADMAP.md).

- Une infrastructure graphique native et indépendante, avec des pilotes GPU propres à LumaOS, notamment pour NVIDIA ([LumaGPUDriver](https://github.com/P1kaCat/LumaGPUDriver)), puis AMD et Intel.
- Une prise en charge de Direct3D 11, Direct3D 12 et Vulkan côte à côte, éventuellement au-dessus d'une base GPU commune. La traduction systématique de DirectX vers Vulkan n'est pas imposée.
- Des couches de traduction réduites lorsque le gain est démontré par des mesures.
- Un compositeur et une interface console conçus pour l'accélération matérielle, avec le rendu CPU conservé en secours et pour le développement.
- L'exécution progressive de jeux PC modernes, évaluée jeu par jeu.

L'architecture précise sera décidée après une étude de faisabilité. Toute implémentation destinée à LumaOS doit être indépendante, distribuable légalement et validée dans son propre environnement d'exécution. Aucun code obtenu en traduisant ou en décompilant un pilote propriétaire n'est intégré au projet.
