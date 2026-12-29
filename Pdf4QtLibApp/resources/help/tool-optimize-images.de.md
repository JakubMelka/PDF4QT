---
title: Bilder optimieren
category: tools
order: 31
summary: Die Bilder eines Dokuments mit eigenen Einstellungen neu komprimieren, Bild für Bild.
keywords: bilder optimieren, bilder, fotos, neu komprimieren, verkleinern, auflösung verringern, dpi, jpeg-qualität, bitonal, schwarz-weiss, graustufen, eigene werte, ausschliessen, ein bild behalten, bildgrösse, welche bilder sind gross, optimize images, images, pictures, photos, recompress, downsample, reduce resolution, dpi, jpeg quality, jpeg, jpeg 2000, jbig2, ccitt, bitonal, grayscale, override, exclude, keep one image, image size, which images are large
related: /tools/optimize.images, /help/tool-optimize-compress, /help/tool-optimize-grayscale, /help/tool-optimize-bitonal, /help/tools
---
«Bilder optimieren» komprimiert die Bilder eines PDF neu, damit die Datei kleiner wird. [Verkleinern](/help/tool-optimize-compress) macht dasselbe mit einer Vorgabe und ist für die meisten Dateien der richtige Anfang. «Bilder optimieren» eignet sich, um jedes Bild zu sehen und Codierung, Auflösung und Farben selbst zu wählen – für alle Bilder zusammen oder für jedes Bild einzeln.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Bilder optimieren** wählen. Oder **Ctrl+K** drücken, *bilder optimieren* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Der linke Bereich listet die Bilder auf, das grösste zuerst. Das Werkzeug misst das Ergebnis sofort: Eine Zeile wechselt zum Beispiel zu *1.2 MB → 310 KB*, und **Zusammenfassung** rechts zeigt die Grösse aller Bilder vorher und nachher.
3. Auf ein Bild klicken. Die Mitte zeigt es **VORHER** und **NACHHER**; die Zeile darunter sagt, wie viel kleiner es wird und ob sich seine Auflösung ändert. **Auf der Seite zeigen** über dem Bild zeigt stattdessen die Seite des Dokuments; **Zurück zum Vergleich** kehrt zurück.
4. Bei Bedarf die Einstellungen ändern: **Ziel-DPI** und **JPEG-Qualität** rechts unter **Einstellungen bearbeiten** wirken am stärksten. Jede Änderung wird neu gemessen.
5. Leidet ein Bild zu stark? Das Bild auswählen und auf **Ausschliessen** klicken, um es zu lassen, wie es ist, oder auf **Eigene Werte**, um ihm eigene Einstellungen zu geben.
6. Auf **Bilder optimieren** klicken. Der Dialog zeigt die Grösse der Bilder vorher und nachher. Wählen, was mit dem Ergebnis geschehen soll, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result).

### Die Liste der Bilder {#the-list-of-the-images}

«Bild 1» ist das erste Bild, das im Dokument gezeichnet wird, «Bild 2» das nächste. Eine Zeile zeigt die Pixel, die tiefste Auflösung, mit der das Bild auf einer Seite gezeichnet wird, den Farbraum, die Komprimierung und die Grösse.

- **Sortieren** ordnet die Liste nach **Seitenreihenfolge**, **Grösste zuerst** oder **Kleinste zuerst**.
- **Alle**, **Eigene Werte** und **Ausgeschlossen** zeigen alle Bilder, jene mit eigenen Einstellungen oder die ausgeschlossenen.
- **Ctrl** oder **Shift** halten, um mehrere Bilder auszuwählen; **Ctrl+A** wählt alle aus.

Eine Zeile kann eine Beschriftung tragen:

| Beschriftung | Bedeutung |
| --- | --- |
| eigene Werte | Das Bild hat eigene Einstellungen |
| behält das Original | Eine neue Codierung wäre nicht kleiner, darum bleibt das Bild, wie es ist |
| ausgeschlossen | Das Bild wurde ausgeschlossen und bleibt, wie es ist |
| inline · beibehalten | Das Bild ist Teil des Seiteninhalts (ein Inline-Bild). Es wird nie geändert |
| in einem Kommentar · beibehalten | Ein Kommentar (ein Stempel, ein Signaturfeld) verwendet das Bild. Es wird nie geändert |
| nicht lesbar, zu gross | Das Bild lässt sich nicht decodieren. Es bleibt, wie es ist, und das Ergebnis zählt es als Problem |

### Die Menüs der Symbolleiste {#the-menus-of-the-toolbar}

| Menü | Auswahl |
| --- | --- |
| **Modus** | **Auto** (Standard): Das Werkzeug schaut jedes Bild an und wählt eine passende Komprimierung – JPEG für Fotos, eine verlustfreie für Zeichnungen, JBIG2 für Schwarz-Weiss. **Benutzerdefiniert**: Nur die eigenen Einstellungen entscheiden; der Algorithmus **Auto** bedeutet dann JPEG für farbige und graue Bilder und JBIG2 für schwarz-weisse |
| **Farbe** | **Auto** (Standard): Das Bild bleibt farbig, ein graues wird als Grau gespeichert und ein rein schwarz-weisses mit 1 Bit. **Beibehalten** behält die Art der Farben, die das Bild in der Datei hat. **Farbe (RGB)**, **Graustufen** und **Bitonal** (schwarz-weiss) wandeln die Bilder um |
| **Ziel** | **Qualität bevorzugen** (Standard) verkleinert ein Bild nur, wenn seine Auflösung mehr als 15 % über dem Ziel liegt. **Minimale Grösse** verkleinert jedes Bild, das über dem Ziel liegt |
| **Optionen** | **Original behalten, wenn grösser** (ein): Ein Bild wird nur ersetzt, wenn es kleiner wird. **Transparenz beibehalten** (ein): Durchsichtige Teile bleiben durchsichtig; ausgeschaltet werden sie weiss |

### Der Bereich «Einstellungen bearbeiten» {#the-settings-editor}

Die Knöpfe **Farbe**, **Graustufen** und **Bitonal** wechseln zwischen drei Gruppen von Einstellungen; für jedes Bild gilt die Gruppe der Farben, in denen es geschrieben wird. Die Beschriftung **Allgemeine Standardwerte** bedeutet, dass die Einstellungen aller Bilder bearbeitet werden, **Eigene Werte**, dass es nur die ausgewählten betrifft.

| Einstellung | Was sie macht | Standard |
| --- | --- | --- |
| **Algorithmus** | **Auto**; **Flate** und **RunLength** sind verlustfrei; **JPEG** ist für Fotos; **JPEG 2000** kann beides sein. Bitonale Bilder haben **CCITT G4** und **JBIG2** statt der JPEG-Varianten | Auto |
| **Ziel-DPI** | Bilder mit höherer Auflösung werden darauf verringert; 0 behält die Auflösung. 110 reicht für den Bildschirm, 300 ist Druckqualität. Höchstens 2400 | 150, Bitonal 300 |
| **Neu berechnen** | Wie die Pixel berechnet werden: **Nächster Nachbar** (grob), **Bilinear**, **Bikubisch**, **Lanczos** (am schärfsten) | Bikubisch |
| **JPEG-Qualität** | 0 bis 100. Eine tiefere Zahl ergibt eine kleinere Datei und mehr sichtbare Schäden | 85 |
| **JPEG-2000-Rate** | 0 ist verlustfrei; eine höhere Rate (bis 1000) komprimiert stärker | 0 |
| **PNG-Prädiktor** | Macht die meisten mit Flate gespeicherten Bilder kleiner | Ein |
| **Schwellenwert** | Nur Bitonal: Pixel, die dunkler sind als diese Zahl (0 bis 255), werden schwarz. **Auto** bestimmt sie aus dem Bild | Auto |

### Einem Bild eigene Einstellungen geben {#give-one-image-its-own-settings}

1. Das Bild oder mehrere Bilder in der Liste auswählen.
2. In der Symbolleiste auf **Eigene Werte** klicken oder unter **Ausgewähltes Bild** die Option **Eigene Einstellungen für dieses Bild** anhaken. Die Zeile bekommt die Beschriftung *eigene Werte*.
3. Die Einstellungen ändern. **Einstellungen bearbeiten** und die Menüs **Modus**, **Farbe**, **Ziel** und **Optionen** gelten jetzt nur für die ausgewählten Bilder. Was nicht geändert wird, folgt den Einstellungen aller Bilder.
4. Nochmals auf **Eigene Werte** klicken, um zu den gemeinsamen Einstellungen zurückzukehren.

### Ein Bild lassen, wie es ist {#leave-an-image-as-it-is}

Das Bild auswählen und auf **Ausschliessen** klicken, die **Leertaste** drücken oder unter **Ausgewähltes Bild** das Häkchen bei **Komprimierung aktivieren** entfernen. Dasselbe nochmals nimmt das Bild wieder auf.

### Ein Bild genau ansehen {#look-at-an-image-closely}

**Ganz** zeigt das ganze Bild, **100 %** seine echten Pixel; ein Doppelklick auf das Bild wechselt dazwischen. Bei 100 % ein grosses Bild ziehen, das Mausrad drehen (mit **Shift** seitwärts) oder die Pfeiltasten drücken, um einen anderen Teil zu sehen; beide Bilder bewegen sich gemeinsam.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die Bilder aller Ebenen werden optimiert, auch jene von ausgeschalteten Ebenen.
- Ein Bild, das auf mehreren Seiten vorkommt, wird einmal gespeichert und optimiert, für die grösste Grösse, in der es gezeichnet wird.
- Inline-Bilder, Bilder in Schriftarten und Bilder von Kommentaren (Stempel, Signaturfelder) werden nie geändert. Text und Zeichnungen bleiben, wie sie sind.
- Eine Angabe zu PDF/A oder PDF/UA (Normen für Archivierung und Barrierefreiheit) wird entfernt, weil das Ergebnis nicht gegen die Norm geprüft wird. Der Dialog weist darauf hin.
- Ein signiertes Dokument lässt sich nur als Kopie speichern, und die Signaturen der Kopie sind nicht gültig.
- Das Werkzeug merkt sich die Einstellungen für das nächste Mal; eigene Werte und Ausschlüsse gehören zu diesem Dokument und werden beim Schliessen des Werkzeugs vergessen.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| *Bilder können mit diesen Einstellungen nicht verkleinert werden* und ein graues **Bilder optimieren** | Kein Bild wird kleiner. Eine tiefere **Ziel-DPI**, einen anderen Algorithmus oder **Minimale Grösse** wählen |
| *Das Dokument hat keine Bilder.* | Es gibt nichts zu optimieren. [Struktur optimieren](/help/tool-optimize-structure) versuchen |
| *Nicht gemessen* | Der Vorgang wurde gestoppt. Auf **Bilder optimieren** klicken oder eine Einstellung ändern, um neu zu messen |
| **Ausschliessen** und **Eigene Werte** sind grau | Kein Bild ist ausgewählt, oder die ausgewählten werden nie geändert (*inline · beibehalten*, *in einem Kommentar · beibehalten*) |
| Der Dialog meldet *Probleme* | So viele Bilder konnten nicht gelesen werden. Sie bleiben, wie sie waren |

### Befehlszeile {#command-line}

PdfTool optimiert die Bilder mit denselben Einstellungen für die ganze Datei. Der Befehl überschreibt seine Eingabedatei, darum mit einer Kopie arbeiten:

```
pdftool optimize --opt-images input.pdf
```

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
