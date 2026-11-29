# Passer une app à CyInstaller

Guide complet à suivre pour chaque application : [implémentation et remplacement de l’updater actuel](../Documentation/DocData/guides/CYINSTALLER-INTEGRATION.fr.md). Il couvre notamment le premier setup, les dossiers cibles vides, la conservation des données et le retrait des anciens mécanismes de mise à jour.

**Règle obligatoire de nommage :** conservez le vrai nom de l’application dans `app.name`, son dossier d’installation par défaut, ses raccourcis et le nom affiché pour sa désinstallation. N’ajoutez jamais `-CyInstaller`, `-Installer` ou `-Setup` : MonApp s’installe dans `MonApp`. Omettez `install.default_dir` si `{programs}/{app.name}` et `{programfiles}/{app.name}` conviennent. Un ancien dossier occupé nécessite une migration vérifiée avant le premier setup, pas un nouveau suffixe ; corriger la valeur par défaut ne déplace pas une installation existante. Voir les [instructions pour agents](../AGENTS.md) et la [procédure de migration](../Documentation/Documentation.html#/fr/updater-migration/directory).

**Choix de l’emplacement :** Program Files n’est pas imposé. Gardez `install.allow_custom_dir: true` pour les setups Windows et Linux `.run`, avec validation des droits et du périmètre. Le dossier parent peut être choisi par l’utilisateur ; seul le nom proposé doit rester celui de l’application. Le `.deb` conserve son emplacement natif contrôlé par le paquet.

Après une correction du moteur, régénérez les installateurs avec la CLI et l’interface correspondantes de la compilation corrigée ; réutilisez les binaires applicatifs inchangés. Un installateur déjà publié conserve son moteur embarqué. Pour les déploiements silencieux répétés et la conservation des données lors d’une récupération, voir [installation](../Documentation/Documentation.html#/fr/install/silent) et [maintenance](../Documentation/Documentation.html#/fr/maintenance/recovery).

Ces fichiers se copient à la racine du repo de l'app. Le manifeste et le changelog suffisent pour générer localement. Si vous adaptez et activez le workflow facultatif, chaque tag `vX.Y.Z` produit une release GitHub complète : setup, setup en ligne, paquet et `update.json`, signé selon le mode choisi.

L’automatisation nécessite une release du moteur réellement disponible et une référence de workflow accessible. Vérifier les accès et les fichiers publiés avant d’utiliser les valeurs d’exemple `@v1` et `0.1.1` ; les contraintes des dépôts privés sont détaillées dans le guide.

```
templates/
├─ .cyinstaller/
│  ├─ cyinstaller.json        manifeste à adapter            (docs/03-manifest.md)
│  └─ hooks/post-install.ps1  exemple de hook (facultatif)
├─ .github/workflows/
│  └─ release.yml             build de l'app + appel de package.yml (docs/10-ci-pipeline.md)
└─ CHANGELOG.md               une section par version, obligatoire (docs/02 §5)
```

## 1. Copier et adapter

Le parcours ci-dessous utilise Ed25519. Le moteur et le Studio proposent aussi [une autorité racine séparée et le mode GitHub sans clé](../Documentation/Documentation.html#/fr/security/trust-modes), depuis lequel une application peut passer plus tard à un mode signé. Le modèle `sign-release.yml` permet de [compiler localement et signer seulement sur Actions](../Documentation/Documentation.html#/fr/publishing/signing-actions), sur demande explicite ; il est facultatif et peut consommer des minutes. Ne copier aucun workflow si vous choisissez une publication entièrement locale.

1. Copier `.cyinstaller/`, `.github/workflows/release.yml` et `CHANGELOG.md` dans le repo de l'app.
2. Dans `cyinstaller.json`, renseigner :
   - `app.id` : `<publisher>.<nom>` en minuscules. **Il ne changera plus jamais** ;
   - `app.name`, `app.publisher`, `source.github` (`owner/repo`) ;
   - `platforms.windows.main_executable` : l'exe principal, tel qu'il est dans le dossier construit.

   Supprimer ensuite ce qui ne sert pas (options, hooks, prérequis). Le `$schema` donne la complétion
   et les erreurs dans VS Code.
3. Mettre l'icône dans `.cyinstaller/assets/icon.ico`, et la licence dans `assets/LICENSE.txt`
   (ou retirer `license` du manifeste).
4. Dans `release.yml`, remplacer l'étape « Build » par la vraie commande de build.
   Elle doit produire **le dossier tel qu'il sera installé** dans `dist/win-x64`, sans dossier
   `_cyinstall/` ni `_hooks/`, qui sont réservés.
5. Si l'app avait un ancien installeur (Inno Setup, NSIS, MSI…), décrire son nettoyage dans `legacy`
   (docs/03 §12) : le désinstaller, migrer la config, supprimer les anciens raccourcis.

## 2. Clé de signature des mises à jour (une fois par app)

Cette étape concerne Ed25519, utilisé par le manifeste modèle. Pour commencer sans clé, remplacez tout son objet `signing` par `{"mode":"github"}`, passez cette étape et omettez `--key` dans la commande de release ci-dessous. Les nouveaux projets Studio démarrent déjà ainsi. Vous pourrez ensuite activer la signature par une mise à jour ; une copie qui l’a adoptée refusera les mises à jour non signées. Voir le [démarrage sans clé et la signature facultative](../Documentation/Documentation.html#/fr/quickstart).

```powershell
cyinstall keygen --out "$HOME\cyinstaller-keys\monapp"
```

- Recopier la clé publique affichée (`ed25519:…`) dans `signing.publisher_key`.
- Si vous utilisez la signature sur Actions, copier le contenu de `publisher.key` dans un secret du repo nommé `CYINSTALLER_SIGNING_KEY` :
  *Settings → Secrets and variables → Actions → New repository secret*.
- Garder `publisher.key` hors du repo, en lieu sûr. Si la clé est perdue, les installations existantes
  ne pourront plus accepter de rotation ordinaire depuis cette clé. La rotation est prise en charge avec
  `cyinstall release --rotate-from` et la chaîne `key_rotations` ; voir le
  [manuel de signature](../Documentation/Documentation.html#/fr/security/rotation).

## 3. Vérifier en local

```powershell
cyinstall manifest validate .cyinstaller/cyinstaller.json
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.0.0 --out out/v1.0.0 --key "$HOME\cyinstaller-keys\monapp\publisher.key"
```

`out/v1.0.0/` contient alors exactement ce que la CI publiera. Le setup
`MonApp-1.0.0-win-x64-setup.exe` peut s'essayer sur la machine.

## 4. Publier

1. Ajouter la section `## [1.0.0] - AAAA-MM-JJ` dans `CHANGELOG.md`.
2. Committer, puis créer et pousser le tag :

   ```powershell
   git tag v1.0.0
   ```

   ```powershell
   git push origin v1.0.0
   ```

3. Le workflow construit l'app, puis `package.yml` vérifie tout (manifeste, CHANGELOG, clé, version
   supérieure à la précédente, `app.id` inchangé) avant de créer la release.

Une version `1.1.0-beta.1` est publiée comme *pre-release* : seuls les utilisateurs du canal `beta` la reçoivent.

## 5. Mises à jour depuis l'app

L'app trouve le moteur dans `<dossier de l'exe>\_cyinstall\`. Elle n'a pas besoin de connaître son `app.id`.

- **C++** : inclure `cyinstall_client.hpp` (publié avec chaque release de CyInstaller) :

  ```cpp
  #include "cyinstall_client.hpp"

  auto r = cyinstall::check();                 // dans un thread, au démarrage
  if (r.update_available())
      cyinstall::show_update_window();         // fenêtre CyInstaller : notes, Mettre à jour / Plus tard
  ```

- **Autres langages** : lancer `_cyinstall\cyinstall.exe --json check --auto` et lire le code de retour
  (0 à jour, 100 disponible, 102 prête), puis `_cyinstall\cyinstall-ui.exe update ui --wait-pid <pid> --relaunch`.
  Détails : docs/08-updater.md.

Après une mise à jour, l'app est relancée avec `--cy-updated-from <ancienne version>` : c'est le moment
d'afficher les nouveautés.
