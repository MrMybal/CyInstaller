# Real portable application acceptance / Application portable réelle

`cymd_portable.py` is an opt-in Linux acceptance test using the actual CyMD editor and its actual **Help → Check for updates** callback. Supply a separately built CyMD directory whose adapter supports CyInstaller's portable marker, relative receipt and local Electron profile. The test does not substitute a sample application or mock the engine. It creates private local signed releases; it does not publish application versions.

Run inside `xvfb-run` with `--engine`, `--app-dir` and `--work`. The application must expose its Node inspector on a loopback port matching `--inspector-port` (default 9237), including after relaunch. A test launcher can supply inspector flags; keep these out of production packages. CyMD's Linux runtime needs its system GTK libraries. Any Chromium `--no-sandbox` flag used for a disposable virtual display is a test-only runtime choice, not a release configuration.

The scenario opens a real Markdown document after moving the portable folder, invokes the application menu, postpones once, then accepts the signed update. It verifies the new application version/PID, relaunch arguments, restored document, portable language/profile, unchanged second copy and engine file verification. It saves before/after editor PNGs and a JSON result. `--prepared-releases` reuses previous immutable acceptance assets to avoid recompressing Electron; use a directory produced by an earlier run of this test. The default release generation copies the supplied application directory before changing its test version.

---

`cymd_portable.py` teste le véritable éditeur CyMD et le rappel de son menu **Aide → Rechercher des mises à jour**. Fournissez une compilation distincte dont le connecteur accepte le marqueur portable CyInstaller, le reçu relatif et le profil Electron local. Le moteur n’est pas simulé. Les versions signées sont des releases locales de test, sans publication.

Lancez sous `xvfb-run` avec `--engine`, `--app-dir` et `--work`. L’inspecteur Node doit écouter uniquement en boucle locale sur `--inspector-port` (9237 par défaut), y compris après relance. Les réglages d’inspection et un éventuel `--no-sandbox` du processus de test ne doivent pas devenir une configuration de release. Les bibliothèques système GTK restent nécessaires à CyMD sous Linux.

Le scénario ouvre un vrai document après déplacement du dossier, appelle le menu de l’application, reporte une fois puis accepte la mise à jour signée. Il vérifie version/PID, arguments de relance, document, langue/profil portable, seconde copie inchangée et fichiers du moteur. Il produit deux captures de l’éditeur et un résultat JSON. `--prepared-releases` réutilise les fichiers immuables d’un essai précédent pour économiser le disque et la compression. La génération par défaut copie le dossier applicatif fourni avant d’en modifier la version de test.
