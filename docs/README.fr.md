# HPControl

[English](../README.md) · [简体中文](README.zh-CN.md) · [हिन्दी](README.hi.md) · [Español](README.es.md) · [العربية](README.ar.md) · **Français** · [বাংলা](README.bn.md) · [Português](README.pt.md) · [Bahasa Indonesia](README.id.md) · [اردو](README.ur.md) · [Русский](README.ru.md)

Numérisez une pile de feuilles recto verso avec un chargeur simple face, créez un PDF dans lequel vous pouvez rechercher du texte et vérifiez le niveau de toner avant d’imprimer. HPControl est une application indépendante pour Windows 11 x64 destinée aux imprimantes et scanners HP compatibles.

**[Télécharger le programme d’installation](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64-Setup.exe)** · [EXE autonome](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64.exe) · [SHA256SUMS](https://github.com/beanbo/HPControl/releases/download/v1.1.0/SHA256SUMS) · [Toutes les versions](https://github.com/beanbo/HPControl/releases/latest)

![Vue d’ensemble de HPControl avec des exemples de niveaux de toner, de papier, de compteur de pages et de file d’impression](../docs/images/hpcontrol-overview.png)

## Premiers pas

1. Installez l’application pour votre compte ou lancez directement le fichier EXE autonome. Les deux fichiers sont dépourvus de signature numérique. Avant de lancer le fichier choisi, comparez son empreinte SHA-256 à celle indiquée dans `SHA256SUMS`.
2. Ajoutez l’imprimante dans Windows, puis sélectionnez-la dans **Devices**. Si une imprimante réseau reste introuvable, essayez **Connect by IP**. Un pilote Windows compatible est nécessaire pour imprimer.
3. Ouvrez **Scan → Scanner** pour prévisualiser une page ou importer une image. Enregistrez votre travail avant de quitter. Par défaut, HPControl reste dans la zone de notification quand vous fermez la fenêtre. Pour quitter, choisissez **Quit** dans le menu de l’icône.

## Fonctionnalités

- **Numérisation recto verso** — Dans **Scan → Two sides**, numérisez les rectos, retournez la pile et numérisez les versos. Vérifiez la première et la dernière paire. Au besoin, inversez l’ordre des versos ou faites-les pivoter de 180°. L’assemblage est possible dès que les deux piles comptent autant de pages.
- **Recherche de texte** — **Scan → OCR** reconnaît localement le texte anglais et russe grâce à Windows OCR. Vérifiez le nom proposé et le texte, puis exportez un PDF avec recherche, un fichier TXT ou un CSV. Contrôlez les cellules des tableaux avant de les utiliser.
- **Pièces d’identité et passeports** — **Scan → ID copy** réunit les deux faces d’une carte ou deux doubles pages sur une feuille A4. Ajustez le recadrage et contrôlez l’aperçu avant d’enregistrer ou d’imprimer.
- **Économie de toner** — Collez une capture d’écran sombre dans **Print & queue → Economy print**. Comparez la version éclaircie à l’original, puis imprimez-la ou enregistrez-la au format PNG. Les pourcentages indiquent le degré moyen d’obscurité de l’image.
- **Gestion de l’imprimante** — Consultez les niveaux de toner, l’historique de consommation et les alertes. Modifiez les réglages par défaut, mettez une impression en pause ou annulez-la.

## Raccourci de numérisation rapide

Quand HPControl est en cours d’exécution, `Ctrl+Shift+S` lance une numérisation depuis toute application. Dans **Preferences → Quick scan shortcut**, saisissez une combinaison ou cliquez sur **Record** et appuyez sur les touches, puis choisissez **Apply**. **Échap** annule la saisie. Désactivez le raccourci pour conserver la combinaison. **Clear** l’efface et **Reset** rétablit la valeur par défaut. Si Windows refuse le nouveau raccourci, le précédent reste actif.

![Réglages pour saisir, appliquer, effacer ou rétablir le raccourci](../docs/images/hpcontrol-shortcut.png)

## Compatibilité et données

L’interface est disponible en anglais et en russe. L’OCR utilise les composants linguistiques Windows correspondants. La détection et la lecture de l’état ont été vérifiées sur une HP Color Laser MFP 179fnw. Les essais de numérisation et d’impression ont utilisé des numérisations simulées et une imprimante virtuelle. Les fonctions eSCL, WIA, de suivi des consommables et de maintenance dépendent du modèle et du pilote.

Les réglages et l’historique du toner sont stockés dans `%LOCALAPPDATA%\HPControl`. Le dossier de numérisation par défaut est `Pictures\HPControl Scans`. Utilisez un réseau local de confiance. Certains protocoles utilisent HTTP en clair. Les opérations de maintenance avec mot de passe nécessitent un certificat HTTPS de confiance. HPControl est indépendant de HP.

[Compilation et tests](../BUILDING.md) · [Signaler un problème](https://github.com/beanbo/HPControl/issues) · [Mentions relatives aux tiers](../THIRD-PARTY-NOTICES.txt)
