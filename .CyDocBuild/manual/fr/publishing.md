---
id: publishing
title: Produire et publier des releases
description: Générer les fichiers de release avec signature facultative et raccorder une application au workflow GitHub réutilisable.
section: Développeurs
parent: quickstart
order: 130
sourceRevision: 11
previous: integration
next: security
---

## Contenu d’une release {#assets}

`cyinstall release` construit un ensemble cohérent à partir du manifeste, de l’application compilée, du changelog et de la clé de signature facultative. Les noms comprennent le nom de fichier de l’application, sa version et sa plateforme lorsque nécessaire. Les distributions du moteur configurées dans ce projet utilisent `win-x64`, `linux-x64` et `linux-arm64`.

| Fichier | Utilité |
| --- | --- |
| ZIP de l’application | Fichiers installés à la racine de l’application. |
| `cyinstaller.json` | Manifeste utilisé pour cette release. |
| `update.json` et `.sig` facultatif | Métadonnées et leur signature Ed25519. Le mode GitHub sans clé omet `.sig`. |
| ZIP du moteur | CLI et interface correspondantes pour la plateforme de release. |
| Setup hors ligne | Contient le payload ; `.exe` sur Windows, `.run` sur Linux. |
| Setup en ligne | Télécharge et vérifie la release selon la politique embarquée du setup. |
| `SHA256SUMS.txt` | Empreintes des fichiers générés. |

Fournissez `--previous` avec le manifeste de mise à jour précédent pour les versions suivantes. Gardez `app.id` stable et préservez la chaîne de confiance. `release-manifest` convient si vous produisez déjà les fichiers individuellement ; consultez ses [options CLI](doc:cli#release-manifest).

## Créer les releases dans le Studio {#studio}

Pour les installeurs du Studio lui-même, son téléchargement portable et son bouton de mise à jour, voir [installer et mettre à jour le Studio](#studio-distribution). Les champs du projet ci-dessous configurent l’application que vous distribuez.

Lancez `CyInstallerStudio` en conservant `cyinstall` et `cyinstall-ui` à côté (`.exe` sous Windows). Créez un dossier de projet ou importez un `cyinstaller.json` existant. L’éditeur couvre l’identité, les exécutables par plateforme, les fichiers sources, les notes de version, les composants/options, les prérequis, l’intégration et la signature. Le manifeste avancé préserve les réglages absents des formulaires.

Les nouveaux projets démarrent en **mode GitHub sans clé** : ils se valident et se génèrent sans clé. Créer une clé de release sélectionne Ed25519 ; les manifestes importés gardent leur politique existante, avec Ed25519 par défaut lorsque `signing.mode` est absent. Choisissez le dossier compilé, la sortie, la plateforme et la version, puis le [mode de vérification](doc:security#trust-modes) et, si vous signez, le lieu de signature. Conservez les clés privées hors du projet, des dossiers applicatifs et des sorties ; `.cyinstaller/studio.json` garde les paramètres publics seulement. **Validez**, corrigez puis **Générez**. Chaque plateforme nécessite son moteur natif et son application. La génération reste locale ; **Envoyer le brouillon et lancer la signature GitHub Actions** déclenche explicitement le workflow facultatif. Node.js, Python et la génération de documentation ne sont pas nécessaires.

## Choisir les formats Linux .run et .deb {#linux-packages}

Dans **Paquet → Formats d’installation Linux** du Studio, sélectionnez **.run**, **.deb** ou les deux. Le format `.run` existant reste activé lorsque cette section est absente. Une même release peut contenir les deux installateurs et une archive portable indépendante. Configurez le moteur avec cette section facultative du manifeste :

```json
"linux_packages": {
  "run": true,
  "deb": {
    "enabled": true,
    "package": "example-myapp",
    "maintainer": "Example Publisher <packages@example.invalid>",
    "depends": "libc6 (>= 2.28)",
    "section": "utils"
  }
}
```

Remplacez l’identité du paquet, le mainteneur et les dépendances d’exemple par vos valeurs. `package` vaut `app.id` par défaut ; un nom Debian utilise des lettres minuscules, chiffres, `+`, `.` ou `-` et comporte au moins deux caractères. L’architecture Debian est `amd64` pour `x64`, ou `arm64` ; une préversion SemVer comme `1.2.0-beta.1` devient `1.2.0~beta.1` dans la base des paquets. La release et l’application affichent toujours le SemVer original.

Générez sur l’architecture Linux correspondante avec `dpkg-deb` disponible ; la génération ne nécessite ni root ni fakeroot. `release` ajoute `App-1.2.0-linux-x64.deb` et son entrée `assets.linux-x64.deb` dans les métadonnées de mise à jour. Mettre `run` à `false` omet le `.run` et le setup en ligne ; les assets payload/moteur normaux restent présents. Pour un installateur individuel, `pack --format run` et `pack --format deb` reprennent les arguments manifeste/payload/version/sortie existants. Windows utilise `--format exe` ou le défaut `native`.

Le `.run` conserve les périmètres utilisateur/machine, composants et hooks de CyInstaller. Le `.deb` est un paquet machine fixe sous `/opt/<app.id>`, avec tous les composants, son updater local et un lanceur de bureau. Le champ Debian `Depends` gère les dépendances système ; les hooks d’installation, actions anciennes et pages interactives de composants/options CyInstaller ne sont pas exécutés par le paquet natif. Gardez les données personnelles dans les emplacements XDG normaux de l’application, hors de l’arborescence `/opt` du paquet. N’écrasez pas une installation `.run` avec un `.deb` ; effectuez d’abord une migration.

**GitHub est la source de release par défaut et suffit.** Publiez ensemble tous les fichiers de release, avec les signatures lorsqu’elles sont activées. Une installation `.deb` sélectionne l’asset `deb` ; CyInstaller le vérifie et demande à APT d’installer ce fichier local. Il n’utilise pas le parcours ZIP pour les fichiers appartenant à dpkg et n’ajoute pas de dépôt éditeur. Les dépendances peuvent encore provenir des dépôts déjà configurés par la distribution. Voir les [mises à jour natives](doc:updates#linux-packages).

## Configurer facultativement un dépôt APT éditeur {#apt}

Laissez **Configurer aussi un dépôt APT éditeur** désactivé pour une distribution uniquement par GitHub. Activez ce choix seulement si vous hébergez déjà un dépôt APT signé, puis renseignez son URL HTTPS, sa suite, ses composants et sa **clé publique OpenPGP** au format ASCII armé dans le Studio. La clé est importée dans les ressources du manifeste ; les clés privées sont refusées. Ce format est distinct de la clé de signature Ed25519 des mises à jour CyInstaller. Ajoutez `apt` dans `linux_packages.deb` si vous utilisez directement le manifeste :

```json
"apt": {
  "enabled": true,
  "uri": "https://packages.example.invalid/myapp",
  "suite": "stable",
  "components": ["main"],
  "key_file": "assets/archive-public.asc"
}
```

Cette option nécessite aussi `gpg` lors de la génération pour valider la clé publique. Le `.deb` contient `/etc/apt/sources.list.d/<package>.sources` et `/usr/share/keyrings/<package>-archive-keyring.asc`, liés par `Signed-By`. La source est un conffile dpkg ; ses modifications locales suivent donc les règles de conservation de dpkg. L’installation ne lance pas `apt update` ; l’hébergement, les index de paquets, la signature OpenPGP et la publication du dépôt restent à la charge de l’éditeur. Le menu de mise à jour CyInstaller continue d’utiliser la release GitHub avec le mode de vérification choisi même lorsque le dépôt facultatif est configuré.

Consultez les contrats natifs Debian du [constructeur de paquets](https://manpages.debian.org/bookworm/dpkg/dpkg-deb.1.en.html) et des [sources APT](https://manpages.debian.org/bookworm/apt/sources.list.5.en.html).

## Publier des copies portables autonomes {#portable}

Activez la cible portable souhaitée dans la page Paquet du Studio, ou ajoutez cette rubrique facultative au manifeste si les deux plateformes sont déclarées :

```json
"portable": {
  "windows": true,
  "linux": true,
  "config": "UserData/config",
  "data": "UserData/data",
  "cache": "UserData/cache",
  "logs": "UserData/logs",
  "preserve": ["profiles"]
}
```

L’application doit déjà prendre en charge ces dossiers locaux. Le Studio ne transforme pas sa logique de stockage. Fournissez un dossier applicatif portable distinct dans le Studio ou avec `release --portable-app-dir` s’il diffère de la compilation installée. Les chemins sont des dossiers relatifs non vides dans la copie portable ; `_cyinstall`, `_hooks`, l’updater autonome et l’exécutable principal ne peuvent pas être des dossiers de données à préserver. Gardez les chemins config/data stables entre les versions.

La release ajoute `*-portable.zip` (prêt à extraire et lancer) et `*-portable-payload.zip` (fichiers applicatifs/updater de mise à jour). Le `update.json`, signé lorsque ce choix est activé, décrit ces deux fichiers à côté des fichiers classiques. Publiez l’ensemble dans la même release applicative accessible anonymement. Le moteur portable sélectionne `portable_payload` ; il ne le remplace jamais par le payload de la compilation installée. Les installations classiques continuent de sélectionner le payload habituel.

Chaque copie extraite contient `CyInstallerUpdate.exe` sous Windows ou `CyInstallerUpdate` sous Linux, ainsi que son moteur et son reçu relatif dans `_cyinstall/`. Elle peut se mettre à jour sans Studio, setup ni enregistrement système. Données, réglages et version précédente restent locaux ; hooks, prérequis et intégrations système sont désactivés pour les opérations portables. Fournissez les runtimes portables nécessaires avec l’application. Voir l’[intégration applicative](doc:app-adoption#portable) et le [parcours utilisateur](doc:updates#portable).

## Changelog et importance {#changelog}

Utilisez une section `## [version] - AAAA-MM-JJ` par version de l’application. Décrivez les changements utiles aux utilisateurs. Les métadonnées distinguent `optional`, `recommended` et `critical`, signalent les mises à jour de sécurité et peuvent imposer une `minimum_version`. Ces valeurs déterminent notamment si une version installée peut ignorer la mise à jour. Voir le contrat [update.json](doc:update-manifest).

## Workflow GitHub réutilisable {#workflow}

Les sources fournissent `.github/workflows/package.yml` et un exemple d’application dans `templates/.github/workflows/release.yml`. Copiez et adaptez l’exemple :

1. Remplacez la compilation d’exemple par votre vraie compilation, produisant le dossier de la plateforme demandée.
2. Réglez les chemins du manifeste et du changelog, et épinglez `cyinstaller_version` sur la release du moteur souhaitée.
3. Dirigez la référence du workflow réutilisable vers l’emplacement où vous publiez celui du moteur. Ne gardez pas un propriétaire/dépôt d’exemple ou une référence mouvante non examinée.
4. Ed25519/racine : placez la clé de release dans `CYINSTALLER_SIGNING_KEY`, jamais le secret racine. Le mode GitHub sans clé ne nécessite aucun secret de signature.
5. Pour Authenticode sur Windows, fournissez éventuellement `WINDOWS_SIGNING_CERT` et `WINDOWS_SIGNING_CERT_PASSWORD` selon les entrées du workflow.
6. Examinez les fichiers générés, puis publiez un tag de version de l’application par votre procédure habituelle.

Les versions comme `1.1.0-beta.1` sont publiées comme préversions. Pour une branche de maintenance, le workflow recherche la plus haute SemVer antérieure à la nouvelle version ; publier une ancienne branche ne la désigne pas comme dernière release principale.

Ces workflows sont fournis par le projet ; leur présence ne prouve pas l’existence d’une release hébergée. La compilation des sources et la génération locale fonctionnent sans publication.

## Séparer releases du moteur et de l’application {#engine}

Le workflow `release.yml` du moteur produit ses binaires Windows/Linux, le schéma et l’en-tête client C++. Celui d’une application consomme cette release et publie les fichiers de release de l’application. Changer la version de votre application ne change ni la version ni le protocole de CyInstaller.

## Compiler localement, signer facultativement avec GitHub Actions {#signing-actions}

Actions est facultatif et peut consommer les minutes du compte. La signature locale et le mode GitHub sans clé ne nécessitent aucun travail distant. Un GitHub Secret ne peut pas être téléchargé dans le Studio. Pour compiler localement puis signer seulement les métadonnées préparées :

1. Sélectionnez GitHub Actions dans le Studio ou utilisez `release --defer-signing`. La sortie contient `CYINSTALLER-SIGNING-PENDING.json` et n’est pas prête pour les utilisateurs.
2. Copiez `templates/.github/workflows/sign-release.yml` dans le dépôt applicatif. Le Studio peut l’exporter sans écraser un workflow existant. Il démarre seulement sur demande explicite, jamais sur push. Révisez-le avant activation.
3. Configurez `CYINSTALLER_ENGINE_URL` et `CYINSTALLER_ENGINE_SHA256` dans les variables du dépôt pour un **ZIP du moteur Linux x64 contenant `cyinstall`** avec les nouvelles commandes. Fixez un vrai build revu ; les anciens moteurs peuvent ne pas les proposer. Pour un téléchargement privé, ajoutez facultativement `CYINSTALLER_ENGINE_TOKEN` avec accès en lecture. Le workflow contrôle cette empreinte indépendante et n’exécute ni le moteur non signé ni les hooks de l’application.
4. Ed25519/racine : secret `CYINSTALLER_SIGNING_KEY` pour la clé de release ; joignez l’autorisation publique en mode racine.
5. Installez GitHub CLI en local puis lancez `gh auth login`. Envoyez/lancez explicitement la signature dans le Studio ou avec la CLI ci-dessous. Le courtier envoie uniquement les fichiers publics décrits, attend sa propre demande, compare les métadonnées retournées octet par octet et vérifie la preuve localement. Un échec laisse le brouillon non publié.

```sh
cyinstall release-sign-github --dir out/v1.0.0 --workflow sign-release.yml --ref main
```

Par défaut, le brouillon signé est conservé. La case explicite du Studio ou `--publish` publie **après** vérification. Une release déjà publiée n’est jamais écrasée. Le mode racine publie d’abord la prerelease publique de confiance indépendante. Assemblez toutes les plateformes dans un répertoire local cohérent avant l’envoi ; les fichiers sans rapport ne sont pas envoyés et les brouillons avec des fichiers supplémentaires inconnus sont refusés.

Vous pouvez aussi finaliser localement avec `cyinstall release-sign --dir out/v1.0.0 --key /protected/publisher.key`. La commande vérifie chaque fichier déclaré, retire le marqueur d’attente et recalcule les empreintes. La publication manuelle après revue reste possible.

## Installer et mettre à jour le Studio {#studio-distribution}

Téléchargez la [release Studio](https://github.com/MrMybal/CyInstaller/releases/tag/v0.1.1) pour Windows x64 ou Linux x64. Windows propose un setup `.exe` ; Linux propose `.run` et `.deb`. Les deux systèmes disposent aussi d’un `*-portable.zip` géré : extrayez toute l’archive et lancez `CyInstallerStudio` (`.exe` sous Windows). Linux nécessite glibc 2.28+ et les bibliothèques graphiques compatibles.

Les setups Windows et `.run` permettent de choisir le dossier d’installation ; Program Files n’est pas obligatoire. Le dossier proposé utilise le vrai nom `CyInstallerStudio`. Le `.deb` natif possède une installation fixe contrôlée par le paquet sous `/opt/cyberalien.cyinstallerstudio`.

Choisissez **Mettre à jour le Studio…** dans la barre latérale. Ce bouton ouvre l’updater du dossier `_cyinstall/` **du Studio lui-même**, indépendamment du projet applicatif ouvert. Enregistrez les changements lorsque le Studio demande à fermer ; annuler l’enregistrement/la fermeture garde le projet ouvert et empêche le remplacement pendant son exécution. Le `CyInstallerUpdate` portable offre le même parcours autonome. Gardez les projets portables dans `Projects/`, préservé pendant les mises à jour, ou hors du dossier du programme.

Le manifeste de release du Studio utilise `signing.mode: github` et le dépôt `MrMybal/CyInstaller` ; aucune clé de signature ni aucun job Actions n’est nécessaire. Le dépôt est public : les recherches et téléchargements en ligne utilisent des requêtes GitHub anonymes, sans identifiant embarqué. Gardez tous les fichiers générés ensemble pour que les copies installées et portables retrouvent le payload et le moteur de leur plateforme.

Les changements des sources postérieurs à la compilation 0.1.1 téléchargeable figurent dans les [notes des sources](https://github.com/MrMybal/CyInstaller/blob/main/VERSION.fr.md#évolutions-des-sources-sur-main). Compilez les sources actuelles pour inclure ces corrections ; une mise à jour de documentation seule ne régénère pas les setups ou moteurs publiés.
