---
title: Farbprobe
category: tools
order: 87
summary: Die Farben eines Drucks simulieren und den Farbumfang prüfen.
keywords: farbprobe, softproof, digitalproof, proof, druckfarben, farben sehen im druck anders aus, farbumfang, farbumfang prüfen, ausserhalb des farbumfangs, icc-profil, farbprofil, cmyk-simulation, rendering-absicht, papierweiss, druckvorstufe, soft proof, soft proofing, proof, print colors, colors look different in print, gamut, gamut check, out of gamut, icc profile, color profile, cmyk simulation, fogra, swop, gracol, rendering intent, paper white, prepress
related: /tools/review.soft-proof, /tools/review.output-preview, /help/color-management, /help/tools
---
«Farbprobe» zeigt am Bildschirm, wie die Farben eines Dokuments gedruckt aussehen werden. Eine Druckmaschine kann nicht jede Farbe drucken, die ein Bildschirm zeigt – leuchtende Blau-, Grün- und Orangetöne sind auf Papier oft matter. Hier ist das zu sehen, bevor der Druck Geld kostet. **Farbumfang prüfen** markiert die Farben, die sich nicht drucken lassen. Das Dokument und seine Datei ändern sich nicht.

Um die einzelnen Druckfarben und zu viel Farbauftrag zu sehen, [Ausgabevorschau](/help/tool-review-output-preview) verwenden.

### Was es braucht {#what-you-need}

Ein **CMYK-Profil** der Druckmaschine und des Papiers: eine kleine Datei (`*.icc`), die beschreibt, welche Farben sich damit drucken lassen. Die Druckerei fragen, welches sie verwendet, zum Beispiel ein FOGRA-, GRACoL- oder SWOP-Profil. PDF4QT bringt keines mit, aber vielleicht hat das System welche, und ein für den Druck erstelltes Dokument kann ein eigenes haben (seine *Ausgabebedingung*). Um ein Profil hinzuzufügen, seine Datei in einen Ordner legen und den Ordner unter [Einstellungen › Farbverwaltung](/settings/color-management#additional-profile-directory) als **Zusätzlicher Profilordner** wählen.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Farbprobe** wählen. Oder **Ctrl+K** drücken, *farbprobe* tippen und auf der Seite des Werkzeugs das Dokument wählen. Die Farbprobe ist sofort eingeschaltet: Die Mitte zeigt die Seite in den Farben des Drucks.
2. In der Symbolleiste auf den Knopf mit dem Namen des Profils klicken und das Profil der Druckmaschine wählen.
3. Links unter **Seiten** auf eine Seite klicken, um sie zu sehen.
4. **Farbprobe** aus- und einschalten, um die Bildschirmfarben mit dem Druck zu vergleichen.
5. Auf **Farbumfang prüfen** klicken. Farben, die das Profil nicht drucken kann, erscheinen in der **Alarmfarbe** (zu Beginn Rot). Rechts eine andere wählen, wenn die Seite selbst rot ist.
6. **Schliessen** beendet die Farbprobe und zeigt das Dokument wie vorher. **Farbprobe eingeschaltet lassen** schliesst das Werkzeug ebenfalls, aber das Dokument im Tab bleibt in den Farben des Drucks.

> [!TIP] Hineinzoomen
> Das Werkzeug zeigt immer die ganze Seite. Um genauer hinzusehen, auf **Farbprobe eingeschaltet lassen** klicken und im Dokument hineinzoomen.

### Die Knöpfe {#the-buttons}

| Knopf | Was er macht |
| --- | --- |
| **Farbprobe** | Zeigt die Seite so, wie das Profil sie drucken würde |
| **Farbumfang prüfen** | Übermalt die Farben ausserhalb des *Farbumfangs* – das ist der Bereich der Farben, die die Druckmaschine drucken kann. Funktioniert auch ohne **Farbprobe** |
| Das Profil | **Aus diesem Dokument** listet die im Dokument gespeicherten Profile auf, **CMYK-Profile** jene des Systems und des eigenen Ordners. Ein Profil, das sich nicht verwenden lässt, ist grau und nennt den Grund. Zu Beginn gilt das Profil des Dokuments, sonst das erste der Liste |
| Die Rendering-Absicht | Wie Farben ersetzt werden, die sich nicht drucken lassen, siehe unten. Zu Beginn **Relativ farbmetrisch** |

| Rendering-Absicht | Wann sie passt |
| --- | --- |
| **Relativ farbmetrisch** | Die übliche Wahl: Druckbare Farben bleiben genau, die anderen wechseln zur nächstliegenden |
| **Absolut farbmetrisch** | Dasselbe, und auch das Weiss des Papiers wird simuliert – die Seite wirkt leicht gelblich oder grau |
| **Wahrnehmungsbezogen** | Fotos: Alle Farben verschieben sich ein wenig, damit die Unterschiede zwischen ihnen sichtbar bleiben |
| **Sättigung** | Diagramme: Die Farben bleiben kräftig, sind aber weniger genau |
| **Auto** | Verwendet die **Rendering-Absicht** aus [Einstellungen › Farbverwaltung](/settings/color-management#rendering-intent) |

Die Druckerei fragen, welche Absicht sie verwendet. Mehr dazu steht unter [Farbverwaltung](/help/color-management#rendering-intents).

### Eine eingeschaltet gelassene Farbprobe ausschalten {#turn-a-kept-proof-off}

Mit **Farbprobe eingeschaltet lassen** zeigt die Statusleiste des Dokuments *Farbprobe: …* mit dem Namen des Profils.

1. Darauf klicken. «Farbprobe» öffnet sich wieder mit den Einstellungen der Farbprobe.
2. Auf **Farbprobe** klicken, um sie auszuschalten.
3. Auf **Schliessen** klicken.

Für eine Farbprobe mit einem anderen Profil dort das Profil wählen und nochmals auf **Farbprobe eingeschaltet lassen** klicken. Die Prüfung des Farbumfangs endet immer mit dem Werkzeug.

### Nur am Bildschirm {#only-on-the-screen}

Die Farbprobe gehört zum Tab des Dokuments. Das Drucken, Exporte, die Miniaturen und die anderen Werkzeuge verwenden sie nie, und sie wird nicht gespeichert. Die Farben am Bildschirm sind nur so genau wie der Bildschirm selbst; für ein verbindliches Ergebnis die Druckerei um einen gedruckten Proof bitten.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| *Kein CMYK-Profil gefunden* | Das Profil der Druckerei besorgen und seinen Ordner unter [Einstellungen › Farbverwaltung](/settings/color-management#additional-profile-directory) hinzufügen, dann das Werkzeug neu öffnen |
| *Die Farbprobe braucht die Farb-Engine Little CMS 2* | **Little CMS** als **Farbverwaltungssystem** unter [Einstellungen › Farbverwaltung](/settings/color-management#color-management-system) wählen. Die Engine **Generisch** kann kein anderes Gerät simulieren |
| Die Ausgabebedingung des Dokuments ist grau | Das Profil ist für RGB- oder Graufarben, oder es fehlt oder ist beschädigt. Ein anderes Profil wählen |
| **Farbprobe eingeschaltet lassen** ist grau | **Farbprobe** ist ausgeschaltet. Einschalten |
| Nichts sieht anders aus | Die Seite hat nur druckbare Farben, zum Beispiel schwarzen Text. Zur Sicherheit **Farbumfang prüfen** einschalten |

Auch bei einem gesperrten Dokument und einem Dokument mit Einschränkungen funktioniert die Farbprobe.

### Assistenten {#assistants}

Ein KI-Assistent kann prüfen, welche Seiten Farben ausserhalb des Farbumfangs haben, siehe [Was Assistenten können](/help/ai-tools).
