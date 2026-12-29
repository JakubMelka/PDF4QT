---
title: Text stapelweise erkennen
category: tools
order: 58
summary: Viele gescannte Dateien in einem Durchgang durchsuchbar machen.
keywords: stapel-ocr, text stapelweise erkennen, stapelverarbeitung, massen-ocr, ocr ordner, viele dateien, mehrere dateien, durchsuchbares pdf, gescannte dateien, textebene, tesseract, viele scans, ganzer ordner, archiv mit scans, textexport vieler dateien, batch ocr, batch recognize text, bulk ocr, ocr folder, many files, multiple files, searchable pdf, scanned files, text layer, tesseract, many scans, whole folder, archive of scans, text export of many files
related: /tools/convert.ocr-batch, /help/tool-convert-ocr, /help/ocr-languages, /help/tools
---
«Text stapelweise erkennen» führt die Texterkennung für eine ganze Liste von PDF-Dateien aus. Zu jeder Datei entsteht eine Kopie mit durchsuchbarer Textebene, ein Textexport oder beides. Die Originale werden nie überschrieben. Für ein einzelnes Dokument, und um die Wörter zu prüfen, [Text erkennen](/help/tool-convert-ocr) verwenden.

### Schritt für Schritt {#step-by-step}

1. In der Seitenleiste des Tabs «Start» [Werkzeuge](/tools) öffnen, auf «Text stapelweise erkennen» und dann auf *Text stapelweise erkennen öffnen* klicken. Oder Ctrl+K drücken und *stapelweise* tippen. Das Werkzeug öffnet sich in einem eigenen Tab; es muss kein Dokument geöffnet sein.
2. Die Dateien mit **Dateien hinzufügen…** oder **Ordner hinzufügen…** hinzufügen oder auf die Tabelle ziehen.
3. Im linken Bereich wählen, wohin die Ausgaben kommen (**Wohin**) und was geschrieben wird (**Was**). Am Anfang bekommt jede Datei eine Kopie neben dem Original mit `_ocr` im Namen.
4. Im rechten Bereich die **Sprachen** des Textes prüfen und die **Modelle** wählen. Das ist die wichtigste Einstellung: Mit einer falschen Sprache hat das Ergebnis viele Fehler. Alle Dateien verwenden dieselben Sprachen.
5. Auf **Stapel starten** klicken. Die Dateien werden nacheinander erkannt, die Seiten einer Datei gleichzeitig. Die Karte im rechten Bereich zeigt den Fortschritt. In anderen Tabs lässt sich inzwischen weiterarbeiten.
6. Die Tabelle zeigt den Zustand jeder Datei, die Anzahl ihrer Wörter und die zu prüfenden Wörter; die Spalte **Nachricht** sagt, warum eine Datei übersprungen wurde oder fehlgeschlagen ist. Auf eine fertige Zeile doppelklicken, um ihr Ergebnis zu öffnen. Ist der Stapel fertig, zeigt **Ergebnis öffnen** die Zusammenfassung.

Zuerst eine oder zwei Dateien ausprobieren. Ist ihr Text gut, den Rest hinzufügen: Die fertigen Dateien werden von selbst ausgelassen.

### Dateien und Ordner {#files-and-folders}

- **Ordner hinzufügen…** fügt die PDF-Dateien des Ordners selbst hinzu, nicht die seiner Unterordner. Verknüpfungen im Ordner wird nicht gefolgt.
- Die Liste fasst höchstens 10'000 Dateien. Eine Datei, die schon in der Liste ist, wird nicht nochmals hinzugefügt.
- **Ausgewählte Datei entfernen** und **Liste leeren** ändern nur die Liste, nie die Dateien.

### Einstellungen der Erkennung {#settings-of-the-recognition}

- Im rechten Bereich stehen nur die Einstellungen, die ein Stapel am meisten braucht. Das Menü der Einstellungen in der Symbolleiste (*Letzte Einstellungen*) übernimmt die Auflösung, das Seitenlayout, die Vorbereitung des Bildes, die Einschränkungen und die eigenen Wörter aus **Letzte Einstellungen von «Text erkennen»** oder aus einem gespeicherten Profil. Um sie zu ändern, sie in «Text erkennen» einstellen oder dort als Profil speichern. **Verwendete Einstellungen** zeigt, was der Stapel verwenden wird.
- **Seiten, die bereits Text haben** und **Seiten mit Text und gescannten Bildern** bedeuten dasselbe wie in [Text erkennen](/help/tool-convert-ocr). Gezeichnete Bereiche werden nicht angeboten, weil ein Stapel keine hat.
- **Ergebnisse auch bei fehlerhaften Seiten schreiben** ist aus: Eine Datei mit einer fehlgeschlagenen Seite schreibt nichts. Einschalten, um die gelungenen Seiten zu behalten.
- **Auflösung grosser Seiten reduzieren** ist aus. Eingeschaltet wird eine Seite, die für den Arbeitsspeicher zu gross ist, mit kleinerer Auflösung gelesen, statt fehlzuschlagen.

### Namen der Ausgaben und vorhandene Dateien {#names-of-the-outputs-and-existing-files}

- Die Ausgaben kommen **Neben der Originaldatei** oder **In den Ordner** der eigenen Wahl. Ihr Name ist der Name des Originals mit dem **Suffix**, am Anfang `_ocr`: Aus `scan.pdf` wird `scan_ocr.pdf`.
- Das Suffix hat höchstens 64 Zeichen, keines von `\ / : * ? " < > |`, und endet nicht mit einem Punkt oder Leerzeichen. Neben dem Original darf es nicht leer sein.
- **PDF mit Textebene schreiben** ist ein. Die gescannten Bilder werden verlustfrei komprimiert oder bleiben mit **Bilder nicht verändern**, wie sie sind.
- **Exporte** fügt den erkannten Text als Text-, hOCR-, ALTO- oder TSV-Datei hinzu.
- **Dateien mit bereits vorhandenen Ausgaben überspringen** ist ein. So lässt sich ein Stapel nochmals starten, und nur die fehlenden Dateien werden bearbeitet. Ist es aus und gibt es schon Ausgaben, fragt das Werkzeug vor dem Start: **Überspringen** oder **Überschreiben**.
- Zwei Dateien, deren Ausgaben denselben Namen hätten, verhindern den Start. Das gilt auch für eine Ausgabe, die eine Datei der Liste ersetzen würde.

### Welche Dateien übersprungen werden und warum {#files-that-are-skipped-and-why}

Die Spalte **Nachricht** der Tabelle nennt den Grund:

- Die Ausgaben der Datei sind schon vorhanden.
- Die Datei braucht ein Passwort. Ein Stapel fragt nach keinem: die Datei öffnen und «Text erkennen» verwenden.
- Die Berechtigungen des Dokuments erlauben nicht, was geschrieben werden soll. Ohne die Berechtigung zum Kopieren werden die Exporte nicht geschrieben; ohne die Berechtigung zum Ändern des Dokuments wird das PDF nicht geschrieben. Eine Datei, für die nichts übrig bleibt, wird übersprungen.

Eine Datei, die sich nicht lesen oder erkennen lässt, wird als fehlgeschlagen gekennzeichnet, und der Stapel macht mit der nächsten weiter.

### Stoppen {#stop}

**Stopp** bricht die laufende Datei ab und schreibt nichts davon. Die vorher fertigen Dateien behalten ihre Ausgaben, die noch nicht begonnenen behalten den Zustand «Wartet». Beim Schliessen des Tabs während eines laufenden Stapels kommt zuerst eine Frage: **Abbrechen und schliessen** oder **Fortfahren**. Ein Fenster hat einen einzigen Tab für den Stapel.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| **Stapel starten** ist grau | Die Statusleiste sagt, warum: Es ist keine Datei in der Liste, keine Sprache angehakt, nichts zum Schreiben gewählt, der Ordner fehlt oder die Modelle sind nicht installiert |
| *Die Sprachmodelle für die Erkennung sind nicht installiert.* | Auf **Verwalten…** klicken und sie herunterladen oder unter **Modelle** «Schnell» wählen |
| *Zwei Dateien des Stapels würden dieselbe Ausgabe schreiben.* | Zwei Dateien mit gleichem Namen aus verschiedenen Ordnern kommen in denselben Ordner. **Neben der Originaldatei** wählen oder sie in zwei Stapeln bearbeiten |
| *Eine Ausgabe würde eine Datei des Stapels überschreiben.* | Das **Suffix** ändern oder die ältere Ausgabe aus der Liste nehmen |
| *Die Dateiliste oder die Einstellungen wurden geändert* | Nochmals auf **Stapel starten** klicken |
| *Ausgaben vorhanden* | Die Datei wurde schon früher bearbeitet. Um sie nochmals zu bearbeiten, **Dateien mit bereits vorhandenen Ausgaben überspringen** ausschalten |
| Wörter fehlen oder sind falsch | Die Sprachen prüfen, dann eine der Dateien in [Text erkennen](/help/tool-convert-ocr) ausprobieren. Dort sind die Seiten zu sehen und die Einstellungen lassen sich ändern |

### Was das Werkzeug nicht tut {#what-the-tool-does-not-do}

- Niemand prüft die Wörter. Ein Ergebnis in [Text erkennen](/help/tool-convert-ocr) öffnen, um es zu korrigieren.
- Es komprimiert die Bilder nie mit Verlust: Ein solches Ergebnis muss in einer Vorschau geprüft werden, und die hat nur «Text erkennen».
- Es lädt keine Sprachmodelle herunter. Sie vor dem Start unter **Verwalten…** holen, siehe [Sprachen der Texterkennung](/help/ocr-languages).
- Es steht KI-Assistenten nicht zur Verfügung.
