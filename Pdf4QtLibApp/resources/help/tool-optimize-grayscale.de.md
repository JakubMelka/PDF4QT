---
title: Bilder in Graustufen umwandeln
category: tools
order: 32
summary: Die Farbbilder eines Dokuments in Grau umwandeln.
keywords: graustufen, grau, grautöne, schwarzweissfotos, bilder umwandeln, farbbilder, farbe entfernen, tinte sparen, einfarbig, entsättigen, grayscale, gray, shades of gray, black and white photos, convert images, color images, remove color, save ink, monochrome, desaturate, devicegray
related: /tools/optimize.grayscale, /help/tool-optimize-bitonal, /help/tool-optimize-images, /help/color-modes, /help/tools
---
«Bilder in Graustufen umwandeln» macht aus den Farbbildern eines PDF Bilder in Grautönen, zum Beispiel um Tinte oder Platz zu sparen. Nur die Bilder ändern sich: Farbiger Text, Zeichnungen und Kommentare behalten ihre Farben.

Drei Dinge sehen ähnlich aus, sind aber verschieden:

- Um ein Dokument in Grau zu sehen, ohne es zu ändern, [Ansicht › Seitenfarben › Graustufen](/help/color-modes) verwenden.
- Um alles in Grau zu drucken, im [Druckdialog](/help/save-and-print#print) **Farbe: Graustufen** wählen.
- Um einen gescannten Text in reines Schwarz und Weiss umzuwandeln, [In Schwarz-Weiss umwandeln](/help/tool-optimize-bitonal) verwenden.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Bilder in Graustufen umwandeln** wählen. Oder **Ctrl+K** drücken, *graustufen* tippen und das Dokument auf der Seite des Werkzeugs wählen.
2. Der linke Bereich zeigt alle Bilder des Dokuments, das grösste zuerst. Die farbigen werden umgewandelt; die anderen sind abgeblendet und mit *bereits grau* oder *Schwarzweiss (1 Bit)* gekennzeichnet.
3. Auf ein Bild klicken, um es in der Mitte **VORHER** und **NACHHER** zu sehen. **Zusammenfassung** rechts zeigt die Anzahl der Farbbilder und ihre Grösse vorher und nachher.
4. Soll ein Bild farbig bleiben, zum Beispiel ein Logo? Es auswählen und auf **Ausschliessen** klicken.
5. Auf **In Graustufen umwandeln** klicken. Der Dialog sagt, wie viele Bilder umgewandelt, ausgeschlossen und übersprungen wurden. Wählen, was mit dem Ergebnis geschehen soll, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result).

Die Standardwerte behalten die Auflösung und eine gute Qualität der Bilder. Es muss also nichts eingestellt werden.

### Die Liste der Bilder {#the-list-of-the-images}

- **Alle**, **Farbe** und **Ausgeschlossen** zeigen alle Bilder, die Farbbilder oder die ausgeschlossenen. **Sortieren** ordnet sie nach **Seitenreihenfolge**, **Grösste zuerst** oder **Kleinste zuerst**.
- **Ctrl** oder **Shift** wählt mehrere Bilder aus, **Ctrl+A** wählt alle aus.
- **Ausschliessen**, die **Leertaste** oder das Kästchen **Dieses Bild umwandeln** unter **Ausgewähltes Bild** lässt die ausgewählten Bilder farbig; noch einmal das Gleiche, und sie werden wieder umgewandelt.
- **Ganz** und **100 %** über dem Bild ändern seine Grösse; ein Doppelklick wechselt zwischen beiden. **Auf der Seite zeigen** zeigt statt des Vergleichs die Seite des Dokuments; **Zurück zum Vergleich** führt zurück.

Ein Bild zählt als Farbbild, wenn die Datei es in Farben speichert, auch wenn es grau aussieht. Es wird ebenfalls umgewandelt – es wird dabei nur kleiner.

Zwei Arten von Bildern behalten immer ihre Farben: *inline · beibehalten* (ein kleines Bild, das direkt im Inhalt einer Seite steht) und *in einem Kommentar · beibehalten* (ein Bild, das ein Stempel oder ein anderer Kommentar verwendet).

### Einstellungen {#settings}

Diese Werte nur ändern, wenn die Grösse der Datei wichtig ist. Es sind die gleichen wie bei [Bilder optimieren](/help/tool-optimize-images).

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| **Algorithmus** | Wie die grauen Bilder komprimiert werden: **Auto**, **Flate** und **RunLength** (verlustfrei), **JPEG** (Fotos), **JPEG 2000** | Auto |
| **Ziel-DPI** | Bilder mit höherer Auflösung werden darauf verkleinert; 0 behält die Auflösung. Höchstens 2400 | 0 |
| **Neu berechnen** | Wie die Pixel eines verkleinerten Bilds berechnet werden | Bikubisch |
| **JPEG-Qualität** | 0 bis 100. Eine kleinere Zahl gibt eine kleinere Datei und mehr sichtbare Schäden | 85 |
| **JPEG-2000-Rate** | 0 ist verlustfrei; eine höhere Rate komprimiert stärker | 0 |
| **PNG-Prädiktor** | Macht die meisten mit Flate gespeicherten Bilder kleiner | Ein |
| **Ziel** (Symbolleiste) | **Qualität bevorzugen** oder **Minimale Grösse** – das zweite verkleinert auch Bilder, deren Auflösung nur wenig über **Ziel-DPI** liegt | Qualität bevorzugen |
| **Optionen** (Symbolleiste) | **Original behalten, wenn grösser**: Die kleinste graue Speicherart wird verwendet; die Farbbilder werden auf jeden Fall umgewandelt. **Transparenz beibehalten**: Durchsichtige Teile bleiben durchsichtig | Beide ein |

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die Bilder aller Ebenen werden umgewandelt. Die Bilder von Kommentaren und Schriften nicht.
- Sonderfarben (spezielle Druckfarben einer Druckerei) in einem Bild werden ebenfalls in Grau umgewandelt, und der Dialog zählt solche Bilder.
- Eine Kennzeichnung als PDF/A oder PDF/UA (Normen für Archivierung und Barrierefreiheit) wird entfernt, weil das Ergebnis nicht anhand der Norm geprüft wird. Der Dialog weist darauf hin.
- Ein signiertes Dokument lässt sich nur als Kopie speichern, und die Signaturen der Kopie sind nicht gültig.
- Ist die Originaldatei einmal überschrieben, lassen sich die Farben nicht zurückholen. Das Original behalten oder eine Kopie speichern.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| *Das Dokument hat keine Farbbilder zum Umwandeln.* | Alle Bilder sind schon grau oder schwarzweiss. Die sichtbaren Farben gehören zu Text oder Zeichnungen, und diese ändert das Werkzeug nicht |
| *Kein Farbbild wird umgewandelt: Die anderen sind ausgeschlossen oder bereits grau.* | Alle Farbbilder sind ausgeschlossen. Eines auswählen und auf **Ausschliessen** klicken, um es umzuwandeln |
| *Nicht gemessen* | Der Vorgang wurde gestoppt. Auf **In Graustufen umwandeln** klicken oder eine Einstellung ändern, um neu zu messen |
| Der Dialog meldet *Probleme* | Einige Bilder lassen sich nicht lesen. Sie bleiben, wie sie waren |

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
