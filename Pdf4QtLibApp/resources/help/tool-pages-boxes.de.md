---
title: Seitenrahmen festlegen
category: tools
order: 26
summary: Medien-, Zuschnitt-, Beschnitt-, Endformat- und Objektrahmen von Seiten für eine Druckerei festlegen.
keywords: seitenrahmen, medienrahmen, zuschnittrahmen, beschnittrahmen, endformatrahmen, objektrahmen, beschnitt, anschnitt, beschnitt hinzufügen, 3 mm beschnitt, schnittmarken, endformat, druckerei, druckvorstufe, page boxes, media box, crop box, bleed box, trim box, art box, bleed, add bleed, 3 mm bleed, trim marks, print shop, prepress, printing house
related: /tools/pages.boxes, /tools/pages.crop, /tools/pages.resize, /help/tools
---
«Seitenrahmen festlegen» bereitet ein Dokument für die Druckerei vor: Das Werkzeug schreibt die Seitenrahmen. Diese sagen der Druckerei, wie gross der Bogen ist, wo die Seite geschnitten wird und wie weit die Bilder über den Schnitt hinausreichen. Der Inhalt der Seiten ändert sich nicht. Um nur die sichtbaren Ränder abzuschneiden, gibt es [Seiten zuschneiden](/help/tool-pages-crop); um das Papierformat zu ändern, [Seitengrösse ändern](/help/tool-pages-resize).

### Die Rahmen {#the-boxes}

| Rahmen | Was er aussagt | Farbe in der Vorschau |
| --- | --- | --- |
| **Medienrahmen** | Der ganze Papierbogen | grau |
| **Zuschnittrahmen** | Was PDF-Programme anzeigen und drucken | blau, gestrichelt |
| **Beschnittrahmen** | Die fertige Seite und der Streifen rundherum, der abgeschnitten wird, damit ein Bild ohne weisse Linie bis zum Rand reicht | rot |
| **Endformatrahmen** | Die fertige Seite nach dem Schneiden | grün |
| **Objektrahmen** | Der Teil mit dem wesentlichen Inhalt; selten verwendet | violett, gestrichelt |

Legt eine Seite ihren Beschnitt-, Endformat- oder Objektrahmen nicht fest, gilt dafür ihr Zuschnittrahmen; das Werkzeug zeigt *nicht festgelegt*.

### Schritt für Schritt {#step-by-step}

Das Beispiel gibt den Seiten 3 mm Beschnitt rund um den Endformatrahmen. Bei der ersten Verwendung hat das Werkzeug genau diese Einstellungen.

1. Das Dokument öffnen, in seiner Symbolleiste auf **Werkzeuge** klicken und **Seitenrahmen festlegen** wählen. Oder **Ctrl+K** drücken, *seitenrahmen festlegen* eintippen und das Dokument auf der Seite des Werkzeugs wählen. Die Mitte zeigt eine Seite mit ihren Rahmen als farbige Linien; die Miniaturen links bestimmen, welche Seite zu sehen ist.
2. Links die **Seiten** prüfen. Das Werkzeug beginnt mit **Alle** oder mit den Seiten, die unter **Miniaturen** ausgewählt sind, wenn es zwei oder mehr sind (siehe [Seiten wählen](/help/tools#choose-pages)).
3. In der Symbolleiste unter **Basierend auf** den Rahmen wählen, von dem aus gemessen wird: **Endformatrahmen**.
4. Unter **Schreiben in** den Rahmen anhaken, der geschrieben werden soll: **Beschnittrahmen**. Es lassen sich mehrere anhaken; alle erhalten dasselbe Rechteck.
5. Rechts unter **Neuer Rahmen = Endformatrahmen +** die Abstände eintippen: 3 mm für **Links**, **Oben**, **Rechts** und **Unten**. Ein positiver Wert macht den neuen Rahmen grösser als den Rahmen, von dem aus gemessen wird, ein negativer kleiner.
6. Das Ergebnis prüfen: Die dicke Linie in der Vorschau ist der neue Rahmen, und **Rahmen von Seite …** zeigt seine Grösse nach einem Pfeil.
7. Auf **Rahmen auf … Seiten setzen** klicken (oder **Ctrl+Enter** drücken). Bis hierhin hat sich das Dokument nicht geändert.
8. Wählen, was mit dem Ergebnis geschieht: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Nach **In diesem Tab behalten** das Dokument mit **Ctrl+S** speichern.

Die Seiten links, oben, rechts und unten sind so gemeint, wie sie auf dem Bildschirm zu sehen sind, auch bei einer gedrehten Seite. Der Knopf mit dem Auge, **Seitenrahmen anzeigen**, blendet die Linien in der Vorschau ein oder aus; das Dokument ändert er nicht.

### Häufige Aufgaben {#frequent-tasks}

| Aufgabe | Einstellungen |
| --- | --- |
| Der ganze Bogen enthält den Beschnitt rund um die Seite schon; die fertige Seite kennzeichnen | **Basierend auf: Medienrahmen**, **Schreiben in: Endformatrahmen**, alle Seiten **-3 mm** |
| Einen Endformatrahmen gleich gross wie die sichtbare Seite machen | **Basierend auf: Zuschnittrahmen**, **Schreiben in: Endformatrahmen**, alle Seiten **0 mm** |
| In PDF-Programmen den ganzen Bogen anzeigen | **Basierend auf: Medienrahmen**, **Schreiben in: Zuschnittrahmen**, alle Seiten **0 mm** |
| Den Bogen gross genug für den Beschnitt machen (die Seiten haben einen Endformatrahmen) | **Basierend auf: Endformatrahmen**, **Schreiben in: Medienrahmen** und **Beschnittrahmen**, alle Seiten **3 mm** |

> [!IMPORTANT] Das Werkzeug fügt keinen Inhalt hinzu
> Ein Beschnittrahmen sagt nur, wie weit die Bilder reichen. Enden die Bilder der Seite am Schnitt, ist der zusätzliche Streifen weiss – der Beschnitt muss im Programm entstehen, in dem die Seite gestaltet wurde.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Nur die Rahmen der gewählten Seiten ändern sich. Text, Bilder, Kommentare und Formularfelder bleiben.
- Ein als PDF/X (ein Standard für Druckereien) gekennzeichnetes Dokument behält die Kennzeichnung. PDF/X verlangt auf jeder Seite einen Endformatrahmen oder einen Objektrahmen.
- Ein signiertes Dokument bleibt signiert: Die Änderung wird nach dem signierten Teil der Datei gespeichert. Ein zertifiziertes Dokument lässt sich nur als Kopie ohne seine Signaturen speichern, siehe [Wenn nur eine Kopie gespeichert werden kann](/help/tools#when-only-a-copy-can-be-saved).

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was erscheint | Was zu tun ist |
| --- | --- |
| *Kein Rahmen ausgewählt* | Unter **Schreiben in** mindestens einen Rahmen anhaken |
| *Grösser als der Medienrahmen: …* | Bestätigen ist möglich, aber PDF-Programme und Drucker schneiden den Rahmen am Rand des Bogens ab. Unter **Schreiben in** auch **Medienrahmen** anhaken oder kleinere Abstände eintippen; der Hinweis nennt den grössten Wert, der passt |
| *Der neue Rahmen von Seite … wäre kleiner als 3 Punkt oder grösser als 14’400 Punkt* | Andere Abstände eintippen |
| *Die Rahmen der Seiten haben diese Werte bereits.* | Es gibt nichts zu ändern |
| **Besitzerpasswort für …** | Der Autor erlaubt keine Änderung des Dokuments. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
