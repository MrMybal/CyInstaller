---
id: publishing
title: Produire et publier des releases
description: Générer les fichiers signés et raccorder une application au workflow GitHub réutilisable.
section: Développeurs
parent: quickstart
order: 130
sourceRevision: 2
previous: integration
next: security
---

## Contenu d’une release {#assets}

`cyinstall release` construit un ensemble cohérent à partir du manifeste, de l’application compilée, du changelog et de la clé de signature. Les noms comprennent le nom de fichier de l’application, sa version et sa plateforme lorsque nécessaire. Les distributions du moteur configurées dans ce projet utilisent `win-x64`, `linux-x64` et `linux-arm64`.

| Fichier | Utilité |
| --- | --- |
| ZIP de l’application | Fichiers installés à la racine de l’application. |
| `cyinstaller.json` | Manifeste utilisé pour cette release. |
| `update.json` et `.sig` | Métadonnées de mise à jour et signature Ed25519 détachée. |
| ZIP du moteur | CLI et interface correspondantes pour la plateforme de release. |
| Setup hors ligne | Contient le payload ; `.exe` sur Windows, `.run` sur Linux. |
| Setup en ligne | Résout et télécharge la release signée. |
| `SHA256SUMS.txt` | Empreintes des fichiers générés. |

Fournissez `--previous` avec le manifeste de mise à jour signé précédent pour les versions suivantes. Gardez `app.id` stable et préservez la chaîne de confiance. `release-manifest` convient si vous produisez déjà les fichiers individuellement ; consultez ses [options CLI](doc:cli#release-manifest).

## Créer les releases dans le Studio {#studio}

Lancez `CyInstallerStudio` en conservant `cyinstall` et `cyinstall-ui` à côté (`.exe` sous Windows). Créez un dossier de projet ou importez un `cyinstaller.json` existant. L’éditeur couvre l’identité, les exécutables par plateforme, les fichiers sources, les notes de version, les composants/options, les prérequis, l’intégration et la signature. Le manifeste avancé préserve les réglages absents des formulaires.

Choisissez le dossier de l’application compilée, la sortie, la plateforme et la version. Conservez la clé privée hors du projet, des dossiers applicatifs et des sorties ; `.cyinstaller/studio.json` ne stocke ni la clé privée ni son emplacement. **Validez**, corrigez les erreurs puis **Générez**. Chaque plateforme nécessite un moteur natif et une application correspondants. Examinez les fichiers avant publication ; le Studio réalise uniquement la génération locale. Node.js, Python et la génération de documentation ne sont pas nécessaires à son utilisation.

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

La release ajoute `*-portable.zip` (prêt à extraire et lancer) et `*-portable-payload.zip` (fichiers applicatifs/updater de mise à jour). Le `update.json` signé décrit ces deux fichiers à côté des fichiers classiques. Publiez l’ensemble dans la même release applicative accessible anonymement. Le moteur portable sélectionne `portable_payload` ; il ne le remplace jamais par le payload de la compilation installée. Les installations classiques continuent de sélectionner le payload habituel.

Chaque copie extraite contient `CyInstallerUpdate.exe` sous Windows ou `CyInstallerUpdate` sous Linux, ainsi que son moteur et son reçu relatif dans `_cyinstall/`. Elle peut se mettre à jour sans Studio, setup ni enregistrement système. Données, réglages et version précédente restent locaux ; hooks, prérequis et intégrations système sont désactivés pour les opérations portables. Fournissez les runtimes portables nécessaires avec l’application. Voir l’[intégration applicative](doc:app-adoption#portable) et le [parcours utilisateur](doc:updates#portable).

## Changelog et importance {#changelog}

Utilisez une section `## [version] - AAAA-MM-JJ` par version de l’application. Décrivez les changements utiles aux utilisateurs. Les métadonnées distinguent `optional`, `recommended` et `critical`, signalent les mises à jour de sécurité et peuvent imposer une `minimum_version`. Ces valeurs déterminent notamment si une version installée peut ignorer la mise à jour. Voir le contrat [update.json](doc:update-manifest).

## Workflow GitHub réutilisable {#workflow}

Les sources fournissent `.github/workflows/package.yml` et un exemple d’application dans `templates/.github/workflows/release.yml`. Copiez et adaptez l’exemple :

1. Remplacez la compilation d’exemple par votre vraie compilation, produisant le dossier de la plateforme demandée.
2. Réglez les chemins du manifeste et du changelog, et épinglez `cyinstaller_version` sur la release du moteur souhaitée.
3. Dirigez la référence du workflow réutilisable vers l’emplacement où vous publiez celui du moteur. Ne gardez pas un propriétaire/dépôt d’exemple ou une référence mouvante non examinée.
4. Enregistrez la clé de signature privée dans le secret GitHub Actions `CYINSTALLER_SIGNING_KEY` de l’application.
5. Pour Authenticode sur Windows, fournissez éventuellement `WINDOWS_SIGNING_CERT` et `WINDOWS_SIGNING_CERT_PASSWORD` selon les entrées du workflow.
6. Examinez les fichiers générés, puis publiez un tag de version de l’application par votre procédure habituelle.

Les versions comme `1.1.0-beta.1` sont publiées comme préversions. Pour une branche de maintenance, le workflow recherche la plus haute SemVer antérieure à la nouvelle version ; publier une ancienne branche ne la désigne pas comme dernière release principale.

Ces workflows sont fournis par le projet ; leur présence ne prouve pas l’existence d’une release hébergée. La compilation des sources et la génération locale fonctionnent sans publication.

## Séparer releases du moteur et de l’application {#engine}

Le workflow `release.yml` du moteur produit ses binaires Windows/Linux, le schéma et l’en-tête client C++. Celui d’une application consomme cette release et publie les fichiers signés de l’application. Changer la version de votre application ne change ni la version ni le protocole de CyInstaller.
