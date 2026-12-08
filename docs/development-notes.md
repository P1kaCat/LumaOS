# Notes de développement de LumaOS

## Cycle de vie des fenetres — 2026-11-10

Le compositeur Ring 3 existant retire les fenetres dont le producteur a disparu,
invalide leur ancien rectangle et transfere le focus a la plus haute fenetre
visible restante, ou a aucune. Les vues publiees restent valides jusqu'a leur
liberation par le lecteur : un client mort pendant un DAMAGE/ACK ne provoque
pas d'unmapping sous le compositeur. Le cache prive et les handles generationnels
existants sont conserves. Le desktop historique conserve ses snapshots statiques.

Dans multi.elf : C demande CLOSE_REQUEST a l'application focalisee ; un second C
termine uniquement ce producteur accorde si la demande est ignoree. Les clients
de demonstration utilisent Q pour une sortie normale, K pour UD2 et I pour
ignorer la demande. X ferme toujours le compositeur. Une exception Ring 3 est
confinee au client ; les exceptions kernel conservent leur traitement existant.
L'ordonnanceur annule un changement de contexte en attente vers un client tue.

Validation locale apres make clean + build complet : tous les tests hotes PASS,
64 cycles de registre avec zero page/mapping restant ; QEMU ci 23/23 et pages
7611 == 7611 ; profil run avec 8 executions ELF 23/23 et pages 7628 == 7628.
Chaque profil exerce 10 cycles a deux clients (fermeture cooperative, sortie
normale, UD2, demande ignoree puis terminaison), soit 20 cycles QEMU au total.
Chaque cycle verifie la recuperation des pages des clients avant de quitter le
compositeur. Les tests couvrent double fermeture, ancien handle, autorisations,
entrees vers un proprietaire mort et snapshot verrouille lors de sa disparition.
L'autre client recoit toujours le clavier apres chaque disparition.

La destruction invalide le rectangle de la fenetre (128x96 pour cette demo) et
utilise le damage tracking existant. Le benchmark existant conserve 512 pixels /
8 presents partiels contre 7782400 pixels / 1920 presents complets ; egalite
exacte avec l'image de reference. Ce compteur mesure le travail, pas les FPS.
Aucune nouvelle validation manuelle n'est revendiquee.

Environnement restaure hors depot : LLVM 23.1.5 et QEMU 11.1.0 portables dans
LOCALAPPDATA/LumaOS-toolchain, ajoutes au PATH utilisateur. Les anciennes entrees
Program Files ne correspondaient plus a des installations presentes. Chocolatey
avait echoue sur les droits/verrous ProgramData. fix_kernel.py reste intact,
local et non suivi. La duree CI passe de 8 a 15 minutes pour les deux suites
QEMU maintenant etendues ; aucun marqueur historique n'a ete retire ou assoupli.

CI du premier checkpoint `6e2bcda` : [Build & Test](https://github.com/P1kaCat/LumaOS/actions/runs/42895819750)
et [xHCI](https://github.com/P1kaCat/LumaOS/actions/runs/42895819471) PASS,
23/23 sur les deux profils Ubuntu, pages 7576 == 7576 / 7580 == 7580.
Le dernier checkpoint ajoute les queues saturees et porte les scenarios a dix
cycles par profil. Sa suite CI verifie aussi ces attentes supplementaires.
Aucune attente historique n'est assouplie. Le prochain bloc est le
redimensionnement controle des fenetres et surfaces ; le bureau complet reste
en developpement.

## Bloc multi-applications et rendu partiel — 2026-09-09

Le compositeur existant est conservé : `desktop.elf` exerce le producteur
historique ; `multi.elf` compile le même compositeur avec `appa.elf` et
`appb.elf`, deux processus Ring 3 vivants et deux surfaces distinctes.
Chaque application peut modifier un carré de 8 × 8 après une touche reçue.
Le compositeur copie les pixels publiés dans son cache privé avant ACK,
puis ne présente que les rectangles invalidés. La liste de dommages est
bornée à 16 rectangles, fusionne les intersections et revient au plein écran
en cas de saturation. Déplacement, visibilité et activation invalident les
zones nécessaires ; les barres de titre au premier plan occultent les clients
derrière pour le hit testing. Cliquer le fond retire le focus clavier.

Lancement : `make run`, puis `run multi.elf` dans le shell LumaOS.
Cliquer un contenu sélectionne son application ; H/J modifient son carré.
V masque/affiche la fenêtre au premier plan, X ferme le compositeur et ses
clients ; F produit une image de référence complète, B compare huit redraws.
Les syscalls 19/20 et les surfaces restent bornés ; ELF est limité à 32 Kio
pour accueillir le compositeur multi-applications (environ 18 Kio).

Validation locale après nettoyage : renderer, input, surfaces, routage et
2 000 rectangles aléatoires PASS ; premier profil QEMU 23/23, pages
7609 == 7609. Tests réels : deux clients, ciblage souris, focus/clavier isolé,
aucune touche après clic sur le fond, transfert à la fenêtre visible,
activation/recouvrement, mise à jour exacte de 64 pixels, égalité d'image
partielle/complète et deux cycles de fermeture/recréation. Profil run avec huit
exécutions ELF : 23/23, pages 7613 == 7613.

Code final `99f1b85` entièrement validé sous Ubuntu :
[Build & Test](https://github.com/P1kaCat/LumaOS/actions/runs/34373862946) et
[xHCI Driver Test](https://github.com/P1kaCat/LumaOS/actions/runs/34373862999)
PASS. Deux profils QEMU **23/23**, pages **7575 == 7575** et **7580 == 7580**.
Tous les nouveaux scénarios et l'égalité d'image partielle/complète passent.

Mesure locale au viewport 1280 × 760, huit redraws de 8 × 8 : plein écran
7 782 400 pixels / 1 920 appels de présentation ; partiel 512 pixels / 8 appels.
Ce sont des compteurs du travail réellement effectué (15 200× moins de pixels,
240× moins d'appels pour ce cas), pas une mesure de temps, de FPS ni un gain
général de performance. Les 23 attentes historiques restent inchangées.
En CI, le viewport contient moins de pixels : plein écran **5 963 776 pixels /
1 536 appels**, partiel **512 pixels / 8 appels**, soit 11 648× moins de pixels
et 192× moins d'appels dans le même scénario de huit redraws. Les attentes
du test sont calculées depuis les dimensions réelles des captures.
Prochain bloc logique : fermeture individuelle des fenêtres et gestion du départ
ou du crash d'un client, avant d'élargir le bureau et le protocole applicatif.

## Routage des applications — 2026-09-09

Syscall 20, requête de 32 octets : READ pour le producteur, SEND et FOCUS
réservés au présentateur ayant reçu la surface. File FIFO de 32 événements
par surface ; -2 indique une pression de file, sans perte silencieuse.
Les changements de focus notifient ancien/nouveau clients atomiquement ; les
touches vers une surface non focalisée et les coordonnées hors contenu sont
refusées. Hit testing, capture et ordre des fenêtres restent en Ring 3.
Le pool CR3 passe de quatre à cinq processus pour init, shell, compositeur et
deux clients ; la limite du scheduler reste huit tâches au total.
Tests hôte des droits, des coordonnées et des files pleines PASS ; la base
QEMU avec rendu partiel conserve 23/23, pages 7624 == 7624.
Validation complète multi-applications et CI : résultats du bloc ci-dessus.

## Checkpoint publication des surfaces — 2026-09-09

Syscall 19 : COMMIT copie un rectangle borné du brouillon RW vers une copie
publiée RO ; DAMAGE retourne la réunion bornée des changements et verrouille
la copie jusqu'à ACK(serial). COMMIT retourne -2 pendant cette lecture.
Grant conserve le comportement précédent en publiant une première image complète.
Tests hôte : rollback draft/copie, isolation, rectangles invalides, fusion,
snapshot inchangé sans commit, ACK invalide et déverrouillage à la fermeture PASS.
Tests Ring 3 et QEMU PASS, 23/23 historiques, pages 7619 == 7619. CI du bloc
multi-applications PASS ci-dessus ; les numéros de publication restent monotones
au repartage, empêchant la réutilisation d'un ancien ACK.

## Validation manuelle rapportée par l'utilisateur — 2026-09-09

Sur `5488a58`, avec `make run` : boot, shell, lancement de `desktop.elf`,
chargement ELF, producteur `paint.elf`, deux fenêtres, souris et déplacement
réel des fenêtres PASS. Le journal contient le partage RO du producteur,
`[DESKTOP9] ready` et deux occurrences de `[DESKTOP9] moved`.
V, X, routage clavier entre applications et pages après fermeture ne sont
pas validés manuellement par ce test. Les validations automatisées précédentes
restent distinctes de ce retour utilisateur.

## Bloc Input Ring 3 et compositeur utilisateur — 2026-09-09

- `9935119` : syscall 17 non bloquant, ABI événement de 24 octets, file bornée
  à 64 entrées et lectures de 1 à 16 événements. Types clavier set 1, pointeur
  absolu dans le viewport et débordement ; zéro signifie aucune entrée.
  Le présentateur obtient le focus au premier appel valide. Les buffers sont
  vérifiés sur toutes leurs pages ; aucun objet kernel n'est exposé.
- `2db1c1b` : syscall 18 et requête de 40 octets pour créer, partager, consulter,
  énumérer et fermer des vues. Quatre surfaces de 128 × 128 pixels au maximum.
  Producteur RW, présentateur explicitement autorisé RO, handles générationnels.
  Vues à `0x3FE00000`, séparées du heap et du pool physique. Les pixels restent
  vivants jusqu'à la dernière vue ; les pages et tables vides sont récupérées
  à la fermeture ou à la terminaison, y compris après une faute Ring 3.
- `desktop.elf` : compositeur isolé en Ring 3. `paint.elf` produit une surface,
  accorde sa vue puis termine. Deux fenêtres minimales utilisent ses pixels.
  Position, dimensions, visibilité, focus et ordre d'affichage restent dans le
  processus utilisateur. Composition CPU par tuiles, présentation via ABI v2.
  Glisser une barre de titre déplace la fenêtre ; V masque/affiche, X termine
  le compositeur et restaure la console. Lancement : `run desktop.elf`.
- Validation locale depuis `make clean` : build complet, tests hôte du renderer,
  des entrées et des surfaces PASS. QEMU : **23/23**, pages **7620 == 7620**.
  Tests supplémentaires : entrées réelles, buffers invalides, épuisement des
  slots, rollback à chaque échec d'allocation/mapping, partage RO, anciens
  handles, deux ordres de terminaison, écriture RO tuant uniquement l'utilisateur,
  déplacement/recouvrement/visibilité vérifiés par captures et deux cycles du
  compositeur. Profil run + huit exécutions ELF : **23/23**, pages **7637 == 7637**.
- Validation Ubuntu CI du code final `e19897f` :
  [Build & Test](https://github.com/P1kaCat/LumaOS/actions/runs/34342600948) et
  [xHCI Driver Test](https://github.com/P1kaCat/LumaOS/actions/runs/34342600947)
  **PASS**. Deux profils QEMU **23/23**, pages **7584 == 7584** et
  **7588 == 7588** avec huit exécutions ELF. Tous les nouveaux tests input,
  surfaces, faute d'écriture RO et compositeur passent aussi sous Ubuntu.
  Bloc Input Ring 3 + fondations du compositeur entièrement validé.
- Limites volontaires : un présentateur, un destinataire RO par surface,
  dimensions immuables, quatre processus simultanés, deux fenêtres de démonstration.
  Pas encore de protocole de commit des pixels, de notifications de dommages,
  de routage d'événements vers les applications ni de bureau complet.
  Le support NX reste une limitation préexistante du paging.
- Prochain bloc : publication explicite des mises à jour de surfaces, rectangles
  modifiés et routage du focus vers les clients, avant d'étendre le bureau.
  Les primitives graphiques existantes, le correctif CP1252 et les 23 marqueurs
  historiques sont conservés. `fix_kernel.py` reste local et hors Git.

Ce document décrit l'architecture mémoire, le système de fichiers, les appels système et l'état des sous-systèmes matériels de LumaOS.

## État validé — 2026-09-08

- Dernier code validé : `640a543`, présentation de surfaces isolées Ring 3.
  [Build & Test](https://github.com/P1kaCat/LumaOS/actions/runs/34234501512) et
  [xHCI Driver Test](https://github.com/P1kaCat/LumaOS/actions/runs/34234501438) PASS.
  Ubuntu/QEMU 6.2 : **23/23** sur les deux profils, pages
  **7602 == 7602** (CI) / **7593 == 7593** (run + relancements).
  Revalidation Windows depuis `make clean` : build complet et tests mémoire
  PASS ; deux profils QEMU **23/23**, pages **7622 == 7622** /
  **7639 == 7639**. Clavier, pointeur, surfaces et huit cycles ELF PASS.
- Correction des régressions **complètement validée** sur `303d27d`.
  [Build & Test](https://github.com/P1kaCat/LumaOS/actions/runs/34140244402) et
  [xHCI Driver Test](https://github.com/P1kaCat/LumaOS/actions/runs/34140244405) PASS.
  Ubuntu 22.04 / QEMU 6.2 : **23/23 marqueurs**, `cat`, `run`, `exit` observés,
  pages libres **7591 == 7591** avant/après terminaison.
- Le harness lie le clavier USB à `ci-video` pour laisser `sendkey` atteindre
  PS/2, tout en testant l'énumération USB. Le marqueur `[XHCI7b1]` supprimé dans
  `f999266` a été restauré. Attentes et script d'injection inchangés.
- Premier run de `797cb89` : échec avant boot sous Linux car IDE et NVMe ouvraient
  le même disque en écriture. `303d27d` utilise une copie `nvme.img` en CI.
  Le correctif CP1252 `6f0ba38` est conservé.
- Phase 9.1 : ébauche `console.c/.h` reprise avec une police ASCII 5x7 en cellules
  8x8, fond transparent, clipping, stride, remplacement des octets hors ASCII.
  Tests du vrai renderer sur mémoire gardée : `python3 tests/test_console.py`.
  Build et QEMU locaux PASS, **23/23**, titre « LumaOS Phase 9 » lisible.
  Capture locale : `build/phase9-renderer.png`.
- Phase 9.2 : console sans allocation sous le titre (y=40), curseur souligné,
  retours ligne/chariot, tabulations, backspace, wrap et scroll. Tests du code C
  avec mémoire gardée PASS (RGB/BGR, viewport minimal, 100 lignes de scroll).
  Initialisation visible dans QEMU + 23/23 PASS.
- Phase 9.3 : syscall 0 conserve la sortie série et écrit aussi via `console_write`.
  L'ABI et le shell Ring 3 existant sont réutilisés ; l'interrupt gate sérialise
  les écritures. La console est initialisée avant init/shell, sans allocation.
  `python3 tests/test_qemu_console.py` lance la configuration CI, vérifie les
  23 attentes, Backspace, help/pid/mem/cat/run/exit, force le scroll et vérifie
  les captures PPM. PASS local, pages **7637 == 7637**. Bloc console complètement validé
  sur `e2e8287` : [Build & Test](https://github.com/P1kaCat/LumaOS/actions/runs/34142172123)
  et [xHCI](https://github.com/P1kaCat/LumaOS/actions/runs/34142172160) PASS.
  Ubuntu/QEMU 6.2 : profil CI **23/23**, pages **7588 == 7588** ;
  profil run **23/23**, pages **7607 == 7607**.
  Validation finale locale : `make clean`, build complet, tests mémoire PASS ;
  profil CI **23/23**, pages **7624 == 7624** ; profil run **23/23**,
  pages **7641 == 7641**. Les deux profils sont intégrés au workflow existant.
- Lanceurs `make run` / `make debug` : copie NVMe séparée et hub USB vide
  servant uniquement à l'énumération xHCI ; clavier et souris restent sur PS/2.
  Le profil `--profile run` du test reprend les arguments du Makefile.
  Le runner supprime ses anciens journaux/captures avant le boot pour éviter
  une fausse détection du shell suivie d'une injection prématurée.
- Phase 9.4 : primitives CPU communes `framebuffer.c/.h` extraites du code
  existant : couleur RGB/BGR, remplissage, rectangle plein/contour, copie
  bornée avec chevauchement. Le boot et le scroll de console les réutilisent.
  Tests sur mémoire gardée, limites entières et 308 copies PASS ; QEMU local
  **23/23**, pages **7636 == 7636**. `c2d4fdf` complètement validé :
  [CI](https://github.com/P1kaCat/LumaOS/actions/runs/34218591180) et
  [xHCI](https://github.com/P1kaCat/LumaOS/actions/runs/34218591147) PASS.
  Ubuntu : profils CI/run **23/23**, pages **7590 == 7590** / **7594 == 7594**.
- Phase 9.5 : souris PS/2 standard trois octets, IRQ12 démasquée après
  initialisation bornée ; IRQ1/IRQ12 dispatchent selon le statut du contrôleur.
  Pointeur logiciel sans allocation, fond sauvegardé/restauré, clipping ;
  la console masque le pointeur pendant ses écritures et son scroll.
  Tests du décodeur et du rendu sur mémoire gardée PASS ; QEMU profil CI
  **23/23**, déplacement/clic/relâchement/restauration exacte PASS,
  Validation finale : nettoyage/build complet/tests mémoire PASS ; profil CI
  pages **7622 == 7622**, profil run **7626 == 7626**, tous deux **23/23**
  avec mouvement/clic/relâchement/restauration exacte. `a834ba3` validé :
  [CI](https://github.com/P1kaCat/LumaOS/actions/runs/34219569397) et
  [xHCI](https://github.com/P1kaCat/LumaOS/actions/runs/34219569423) PASS.
  Ubuntu : **23/23** sur les deux profils, pages **7587 == 7587** / **7591 == 7591**.
- Décision utilisateur du 2026-09-08 : le compositeur sera un **processus
  utilisateur isolé**, avec surfaces bornées et interface d'événements ;
  ne pas construire le gestionnaire de fenêtres dans le noyau.
- Phase 9.6 : syscall 13 `graphics_info(buf, 16)` : version, dimensions du
  viewport sous le titre, format RGB/BGR. Aucune adresse physique exposée.
  Le programme ELF existant vérifie depuis Ring 3 le cas valide, la taille,
  un pointeur noyau, une page texte en lecture seule et une limite de page.
  Build/QEMU local **23/23**, pages **7620 == 7620**. Validé en CI dans
  `b740106` : [Build & Test](https://github.com/P1kaCat/LumaOS/actions/runs/34228458110)
  et [xHCI](https://github.com/P1kaCat/LumaOS/actions/runs/34228458208) PASS.
- Prérequis du compositeur : emplacements de processus/CR3 réutilisables.
  L'ancien compteur monotone épuisait quatre espaces d'adressage après la
  séquence de démonstration. Reproduction : six exec supplémentaires échouaient.
  Le pool conserve la limite simultanée de quatre, libère les pages/slots à
  la terminaison et sur échec du chargement ; le scheduler réutilise les tâches
  terminées sans écraser la pile en cours. Huit exec QEMU PASS, **23/23**,
  pages **7620 == 7620**. Le profil CI run teste `--repeat-exec`.
  Ubuntu sur `b740106` : **23/23**, pages **7586 == 7586** (CI) /
  **7606 == 7606** (run avec huit exécutions).
- Phase 9.7 (`640a543`) : ABI graphique v2, syscalls 14/15/16
  acquire/present/release. Surfaces privées du processus, copie de rectangles
  validés (stride, source, destination, pages accessibles, débordements).
  Un seul propriétaire de présentation ; un second processus est refusé.
  Le pointeur est masqué/restauré pendant la copie ; le titre reste protégé.
  QEMU teste des requêtes valides et invalides, deux processus simultanés,
  release/reacquire et huit cycles parent/enfant sans fuite. CI PASS ci-dessus.
  Ce socle ne constitue pas encore un compositeur : le partage de surfaces
  entre applications, les événements Ring 3 et les fenêtres restent à construire.
- Limites : clavier/souris USB HID et matériel réel non validés.
- Réseau : marqueur d'initialisation présent mais aucune réponse ping établie ;
  le message UDP seul n'est pas une preuve de transmission effective.
- Logs/captures locaux ignorés par Git : `build/console-serial.log`,
  `build/console-qemu.log`, `build/console-{before,after}.ppm`.
  Replay durable : `python3 tests/test_qemu_console.py` (profil CI par défaut).

---

## 1. Architecture Mémoire

LumaOS est un système d'exploitation 64-bit (x86_64) fonctionnant en *long mode* avec *identity mapping*.

### Boot & Kernel
- **Bootloader** : UEFI (OVMF) écrit en C (`boot/efi/efi_main.c`).
- **Kernel** : Freestanding ELF64 chargé à `0x100000` (1 Mo), sans higher-half mapping.
- **Handoff Structure** (`handoff.h`) : Transmet au kernel le framebuffer graphique (adresse, résolution, pitch, format BGR/RGB), la table de mémoire UEFI et le pointeur vers la table ACPI RSDP.

### Pagination (Paging)
- Tables de pages à 4 niveaux (PML4, PDPT, PD, PT).
- **Identity mapping** initial : 4 Go mappés en pages de 2 Mo (`0x83` = Present | Writable | Huge).
- **Pages Kernel** : Supervisor-only (`0x83` / `0x03`).
- **Région User** : À partir de `0x800000` (8 Mo) avec flags U/S (`0x87` / `0x07` = Present | Writable | User).
- **CR3 séparé** : Chaque processus possède son propre PML4 et son espace d'adressage virtuel isolé.
- **Mapping dynamique 4 Ko** : Fonctions `map_page()` et `unmap_page()` avec allocation dynamique de tables de pages intermédiaires et invalidation TLB (`invlpg`).
- **Gestion du Page Fault (`#PF`)** :
  - Page non présente dans la région heap ou stack utilisateur $\rightarrow$ Allocation paresseuse (*lazy allocation*).
  - Violation de privilège ou adresse hors limites $\rightarrow$ Terminaison du processus fautif sans crash kernel.

### Allocateur Physique (Physical Page Allocator)
- Allocation et désallocation par tranches physiques de 4 Ko (`PAGE_SIZE = 4096`).
- `alloc_page()` : Alloue une page physique libre.
- `free_page(p)` : Remet une page dans la liste chaînée des pages libres.
- `count_free_pages()` : Retourne le nombre total de pages disponibles.
- Zéro fuite mémoire vérifiée par régression (`free pages: before == final`).

### Heap Kernel
- Allocateur bump linéaire minimaliste `kmalloc(size)`.
- Initialisé à partir de la mémoire physique disponible après le kernel.

### Mémoire Utilisateur (Userland Memory Layout)
- **Code utilisateur** : Chargé à `0x800000` (Ring 3, DPL=3).
- **Stack utilisateur** : Située entre `0xA00000` et `0xC00000`, grandissant dynamiquement vers le bas via page fault.
- **Heap utilisateur** : Débute à `0x1000000`, manipulable via le syscall `sbrk`.
- **Nettoyage automatique** : `free_user_pages()` désalloue les pages de code, de pile, de heap ainsi que les tables de pages (PT/PD) associées lors de la terminaison du processus.

---

## 2. Processus et Ordonnanceur

- **Ordonnanceur préemptif Round-Robin** :
  - Fréquence PIT : 50 Hz (`system_ticks` incrémenté tous les 20 ms).
  - Tâches limitées à `MAX_TASKS = 8`.
- **États d'une tâche** :
  - `READY` : Prête à être exécutée.
  - `RUNNING` : En cours d'exécution sur le processeur.
  - `SLEEPING` : Endormie jusqu'à une échéance `wake_tick` (géré par `sleep()`).
  - `TERMINATED` : Tâche terminée, en attente de recyclage / libération des ressources.
- **Structure `task`** : Contient `rsp`, `pid`, `state`, `is_user`, `cr3`, `kernel_rsp`, `wake_tick`, etc.
- **Commutation de contexte** : Sauvegarde et restauration des registres en assembleur (`isr.S`) avec retour via `iretq`.
- **Modèle de processus** :
  - `init` (PID 1) : Exécute les tests de non-régression puis charge le shell interactif via `spawn` (syscall 11).
  - `shell` (PID 2) : Shell interactif Ring 3.

---

## 3. Appels Système (Syscalls)

Invoqués via l'interruption logicielle `int 0x80` (vecteur 128, DPL=3).
Les arguments sont passés dans les registres x86_64 standards (`RAX` = ID du syscall, `RDI`, `RSI`, `RDX`, `R10`, `R8`, `R9`).

| ID | Syscall | Paramètres | Description |
|---:|---|---|---|
| `0` | `write` | `RDI`: ptr buffer, `RSI`: len | Écrit une chaîne vers la sortie série |
| `1` | `exit` | `RDI`: exit code | Termine le processus courant et libère sa mémoire |
| `2` | `getpid` | *aucun* | Retourne le PID du processus courant |
| `3` | `sbrk` | `RDI`: incr | Ajuste le break du heap utilisateur |
| `4` | `read` | `RDI`: ptr buffer, `RSI`: max_len | Lit depuis le buffer clavier (non bloquant) |
| `5` | `sleep` | `RDI`: ticks | Endort le processus pour N ticks (50 ticks ≈ 1s) |
| `6` | `yield` | *aucun* | Cède immédiatement le processeur à une autre tâche |
| `7` | `getpages`| *aucun* | Retourne le nombre de pages physiques libres |
| `8` | `open` | `RDI`: ptr path | Ouvre un fichier FAT32 $\rightarrow$ retourne un `fd` |
| `9` | `close` | `RDI`: fd | Ferme un descripteur de fichier |
| `10`| `read` (VFS) | `RDI`: fd, `RSI`: ptr buf, `RDX`: len | Lit N octets depuis un descripteur de fichier |
| `11`| `spawn` | `RDI`: entry_point | Crée et démarre un nouveau processus utilisateur |
| `12`| `exec` | `RDI`: ptr path | Charge et exécute un binaire ELF64 depuis le disque |

*Note : Les pointeurs passés par le Ring 3 sont validés via `validate_user_ptr()` et `copy_str_from_user()` pour garantir qu'ils pointent vers des pages utilisateur valides.*

---

## 4. Clavier et Entrées

- **Matériel** : Contrôleur clavier PS/2 (IRQ 1).
- **Protocole** : Scancode Set 1.
- **Ring Buffer** : Tampon circulaire de 256 octets dans le kernel.
- **Disposition AZERTY FR native** :
  - Table sans Shift (`scancode_map`) : minuscules, ponctuation de base.
  - Table avec Shift (`scancode_shift_map`) : chiffres 1-0, majuscules, caractères complémentaires.
  - Gestion des scancodes Make/Break pour Shift gauche (`0x2A` / `0xAA`) et droit (`0x36` / `0xB6`).
  - Fonctionnement vérifié sur clavier physique AZERTY et via injection QEMU `sendkey`.

---

## 5. Stockage et Système de Fichiers (Phase 6)

### Pile de stockage
$$\text{Userland} \longrightarrow \text{Syscalls (open/close/read/exec)} \longrightarrow \text{VFS} \longrightarrow \text{FAT32} \longrightarrow \text{Driver ATA/IDE PIO} \longrightarrow \text{Disque physique/virtuel}$$

- **Driver ATA/IDE PIO** (`ata.c` / `ata.h`) :
  - Mode PIO LBA28 sur ports I/O Primaires (`0x1F0-0x1F7`, `0x3F6`).
  - Détection du nombre de secteurs via la commande `IDENTIFY` (`0xEC`).
  - Lecture secteur par secteur (`ata_read_sector`).
- **Système de fichiers FAT32** (`fat32.c` / `fat32.h`) :
  - Parsing complet du BPB (Bios Parameter Block) et de l'EBPB.
  - Gestion des clusters, chaînes FAT (FAT1/FAT2) et répertoires au format 8.3.
  - Support des fichiers multi-clusters.
  - Parcours du répertoire racine (`fat32_list_root`) et recherche de fichiers (`fat32_lookup`).
- **Couche VFS** (`vfs.c` / `vfs.h`) :
  - Table globale de 8 descripteurs de fichiers (`MAX_FDS = 8`).
  - Maintien de la position courante (`offset`), de la taille et du cluster en cours de lecture.
  - Gestion de la fin de fichier (`EOF`) et validation des accès.
- **Chargeur de binaires ELF64** (`user.c`, `elf.h`) :
  - Validation de l'en-tête ELF (Magic, 64-bit, Little Endian, x86_64, `ET_EXEC`).
  - Parsing des `Program Headers` (`PT_LOAD`).
  - Allocation et mapping de pages virtuelles aux adresses `p_vaddr`.
  - Copie des segments de code/données et mise à zéro de la section BSS.
  - Démarrage de l'exécution au point d'entrée `e_entry`.

---

## 6. Architecture Matérielle & Drivers (Phase 7)

### Énumération du Bus PCI (Phase 7a.1)
- Accès au *Configuration Space* PCI via ports I/O `0xCF8` (Address) et `0xCFC` (Data).
- Scan complet du Bus 0 (32 slots $\times$ 8 fonctions).
- Lecture des identifiants Vendor/Device, Classes, Subclasses, Prog IF, BARs et Header Type.
- Fonctions de recherche `pci_find_device()` et `pci_find_class()`.

### Parsing ACPI (Phase 7a.2)
- Récupération du pointeur RSDP via la structure de handoff UEFI.
- Validation du checksum RSDP (signature `"RSD PTR "`).
- Découverte et validation de la table XSDT (64-bit).
- Parsing des tables :
  - **MADT (Multiple APIC Description Table)** : Local APIC base, I/O APIC entries, Interrupt Source Overrides.
  - **FADT (Fixed ACPI Description Table)** : Ports PM, registres SMI/SCI.
  - **MCFG** : Base MMIO PCIe ECAM.

### Gestionnaires d'Interruptions LAPIC & I/O APIC (Phase 7a.3)
- Désactivation complète du PIC 8259 hérité (masquage de toutes les IRQ).
- Initialisation et activation du **Local APIC (LAPIC)** : Registre SVR, TPR = 0, envoi d'EOI APIC pour acquitter les interruptions.
- Initialisation de l'**I/O APIC** :
  - Configuration de la table de redirection (24 entrées).
  - Prise en compte des *Interrupt Source Overrides* ACPI (ex: IRQ0 Timer routé vers GSI 2).
  - Routage des ISA IRQs 0-15 vers les vecteurs 32-47.

### Routage des Interruptions PCI (Phase 7a.4)
- Lecture des registres PIRQ du chipset PIIX3 (`0x60-0x63`).
- Association des broches INT A/B/C/D vers les GSIs 16-19.
- Configuration des vecteurs IDT 48-51 (Level-triggered, Active-low).

### Contrôleur USB xHCI (Phase 7b)
- **Découverte (7b.1)** : Détection de la classe PCI `0x0C / 0x03 / 0x30`, lecture et mapping MMIO du BAR0 64-bit, lecture des Capability Registers (`CAPLENGTH`, `HCIVERSION`, `HCSPARAMS1-3`, `HCCPARAMS1`, `DBOFF`, `RTSOFF`).
- **Reset & Anneaux (7b.2)** :
  - Arrêt et Reset du contrôleur (`USBCMD.HCRST`).
  - Allocation et programmation du tableau DCBAA (`DCBAAP`).
  - Allocation du **Command Ring** (256 TRBs terminés par un Link TRB avec toggle cycle).
  - Allocation de l'**Event Ring** (256 TRBs) et de la table **ERST** (Event Ring Segment Table).
  - Configuration de l'Interrupter 0 (`IMAN`, `ERSTSZ`, `ERSTBA`, `ERDP`).
  - Démarrage du contrôleur (`USBCMD.RUN = 1`, `USBSTS.HCH == 0`).
- **Commandes & Ports (7b.3)** :
  - Moteur de soumission de commandes (`xhci_send_command`) avec sonnerie Doorbell 0.
  - Réception et acquittement des événements de complétion sur l'Event Ring via `ERDP`.
  - Commandes `NO_OP` et `ENABLE_SLOT`.
  - Détection de présence matérielle (`PORTSC.CCS`), réinitialisation de port (`PORTSC.PR`), lecture de la vitesse de négociation (USB Full/Low/High/SuperSpeed).
- **Énumération & Transferts de Contrôle (7b.4)** :
  - Allocation des contextes xHCI (Input Control, Slot, EP0) et Device Context dans `DCBAA[Slot_ID]`.
  - Exécution de la commande `ADDRESS_DEVICE` (TRB Type 11).
  - Émission de la requête standard `GET_DESCRIPTOR` via l'anneau de transfert EP0 (Setup Stage $\rightarrow$ Data Stage $\rightarrow$ Status Stage).
  - Parsing du descripteur de périphérique USB standard (Vendor ID, Product ID, Device Class, Number of Configurations).

### Contrôleur Stockage AHCI / SATA (Phase 7c)
- Découverte PCI de la classe `0x01 / 0x06 / 0x01` (ou contrôleur Intel ICH9).
- Mapping MMIO de l'ABAR (BAR5) et activation du mode AHCI (`GHC.AE = 1`).
- Énumération des 32 ports implémentés (`PI` bitmask).
- Détection de présence matérielle (`PxSSTS.DET == 3`) et lecture de signature (`AHCI_SIG_ATA` pour disques durs/SSD SATA, `AHCI_SIG_ATAPI` pour lecteurs optiques).
- Allocation et programmation des structures Command List (`PxCLB`) et Received FIS (`PxFB`), et démarrage du port (`PxCMD.ST | PxCMD.FRE`).

### Contrôleur Stockage NVMe PCIe (Phase 7d)
- Découverte PCI de la classe `0x01 / 0x08 / 0x02` (NVM Express).
- Mapping MMIO de BAR0 64-bit et lecture des capacités / version (`CAP`, `VS`).
- Allocation et programmation de l'Admin Submission Queue (`ASQ`, 64 entrées) et de l'Admin Completion Queue (`ACQ`, 64 entrées) via `AQA`.
- Activation du contrôleur (`CC.EN = 1`) avec vérification de l'état prêt (`CSTS.RDY = 1`).
- Envoi de la commande Admin `IDENTIFY Controller` (Opcode 0x06) avec sonnerie du Doorbell SQ 0 et lecture du modèle et numéro de série du SSD.

### Contrôleur Audio Intel High Definition Audio (HDA) (Phase 7e)
- Découverte PCI de la classe `0x04 / 0x03 / 0x00`.
- Mapping MMIO de BAR0 64-bit.
- Séquence de réinitialisation matérielle (`GCTL.CRST = 0` puis `GCTL.CRST = 1`).
- Détection des codecs connectés via `STATESTS`.
- Allocation et démarrage des anneaux CORB (Command Outbound Ring Buffer) et RIRB (Response Inbound Ring Buffer).

---

## 7. Sous-Système Réseau (Phase 8)

### Driver Ethernet Intel e1000 (82540EM / Gigabit)
- Découverte PCI du contrôleur réseau (Device ID `8086:100E` ou classe réseau).
- Mapping MMIO de BAR0 et configuration du lien (`CTRL.SLU = 1`).
- Lecture de l'adresse MAC matérielle via registres `RAL0`/`RAH0` ou EEPROM (`EERD`).
- Allocation de l'anneau de réception RX (32 descripteurs de buffers 2 Ko) et configuration de `RCTL`.
- Allocation de l'anneau d'émission TX (16 descripteurs de buffers 2 Ko) et configuration de `TCTL`.
- Moteur d'émission de trames Ethernet (`e1000_send_packet`) et de réception (`e1000_recv_packet`).

### Pile Réseau TCP/IP (Phase 8 — `net.c`)

**Structure de l'Interface Réseau** (`struct net_if`) :
- Adresse MAC (copiée depuis le driver e1000), IPv4 `10.0.2.15`, masque `255.255.255.0`, passerelle `10.0.2.2`, DNS `10.0.2.3` (réseau QEMU `-netdev user`).
- Compteurs de statistiques : `rx_packets`, `tx_packets`, `rx_bytes`, `tx_bytes`.

**Couche Liaison Ethernet II** :
- `eth_send(dst_mac, ethertype, payload, len)` : Construit une trame Ethernet II (header 14 octets + payload), padding à 60 octets minimum, puis appelle `e1000_send_packet`.
- `net_poll()` : Lit les paquets reçus avec `e1000_recv_packet` et les dispatche par EtherType (`0x0806` → ARP, `0x0800` → IPv4).

**Protocole ARP** :
- Cache ARP : Tableau de 16 entrées (`struct arp_entry { ip, mac[6], valid }`). Recherche O(n).
- `arp_resolve(ip, mac_out)` : Si IP en cache → retour immédiat. Sinon, envoi d'une requête ARP broadcast (*who-has*) puis polling de `net_poll()` jusqu'à réception de la réponse (ou timeout).
- `handle_arp(packet, len)` : Insère l'émetteur dans le cache. Si opération = REQUEST et `target_ip == our_ip`, envoie une réponse ARP unicast (*is-at*).

**Protocole IPv4** :
- `net_checksum(data, len)` : Somme en complément à 1 sur 16 bits (RFC 791).
- `ipv4_send(dst_ip, protocol, payload, len)` : Construit un en-tête IPv4 (version 4, IHL = 5, TTL = 64, Don't Fragment `0x4000`), calcule le checksum, détermine le prochain saut (même sous-réseau → direct, sinon → `g_net_if.gateway`), résout l'adresse MAC via `arp_resolve`, et envoie via `eth_send`.

**Protocole ICMP** :
- `icmp_ping(dst_ip, seq)` : Construit un paquet Echo Request (type 8, code 0) avec identifiant `0x1234` et 32 octets de payload. Calcule le checksum ICMP et appelle `ipv4_send` avec `IP_PROTO_ICMP`.
- `handle_ipv4 → ICMP` : Répondeur automatique : si le paquet reçu est un Echo Request destiné à notre IP, construit un Echo Reply (type 0), recalcule le checksum et envoie via `ipv4_send`.

**Protocole UDP** :
- `udp_send(dst_ip, src_port, dst_port, data, len)` : Construit un en-tête UDP (8 octets, checksum = 0 optionnel en IPv4) et envoie via `ipv4_send` avec `IP_PROTO_UDP`.

**Fonctions Utilitaires** :
- `htons / ntohs / htonl / ntohl` : Conversions Byte Order (Little Endian hôte ↔ Big Endian réseau).
- `print_ip(ip)` : Affichage d'une adresse IPv4 au format pointé sur la liaison série.


