---
title: Hörbuch erstellen
category: tools
order: 75
summary: Den Text eines Dokuments vorlesen lassen und als Audiodatei speichern.
keywords: hörbuch, pdf zu audio, pdf zu mp3, sprache, sprachausgabe, text zu sprache, stimme, vorlesen, erzählen, wav, tondatei, audiodatei, anhören, kopfzeilen überspringen, aussprache, audio book, audiobook, pdf to audio, pdf to mp3, speech, text to speech, voice, read aloud, narrate, wav, sound file, listen, tts, skip headers, pronunciation
related: /tools/convert.audiobook, /help/read-aloud, /help/tool-convert-extract-text, /help/tools
---
«Hörbuch erstellen» liest den Text eines Dokuments mit einer Stimme des Systems und speichert die Sprache als Audiodatei (WAV), die sich überall abspielen lässt. Was gelesen wird, in welcher Reihenfolge und wie, ist frei wählbar. Das Dokument wird nicht geändert. Das Werkzeug funktioniert unter Windows; um ein Dokument ohne Datei anzuhören, [Vorlesen](/help/read-aloud) verwenden.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Hörbuch erstellen** wählen. Oder **Ctrl+K** drücken, *hörbuch erstellen* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Der linke Bereich zeigt den **Textfluss**: jeden Absatz, jede Überschrift und jedes andere Element des Textes, in der Reihenfolge, in der gelesen wird. Ein Element anklicken, um es in der Mitte auf seiner Seite eingerahmt zu sehen.
3. Überspringen, was nicht zu hören sein soll, zum Beispiel Kopfzeilen, Notizen oder Tabellen: die Elemente auswählen und **Delete** drücken. Siehe [Viele Elemente auf einmal auswählen](#select-many-items-at-once).
4. In der Symbolleiste auf **Stimme** klicken und eine Stimme wählen; die Stimmen sind nach Sprache geordnet. Rechts auf **Hörprobe abspielen** klicken, um sie zu hören – sie liest das ausgewählte Element.
5. Bei Bedarf rechts **Tempo** und **Lautstärke** einstellen.
6. Unter **Zusammenfassung** die **Geschätzte Dauer** und die **Geschätzte Grösse** ansehen, dann auf **Hörbuch erstellen** klicken.
7. Ist die Aufnahme fertig, im Dialog Name und Ordner der Datei prüfen und auf **Hörbuch speichern** klicken.

Für einen kurzen Test alle Elemente ausser den ersten paar überspringen und die Datei erstellen; danach holt **Rückgängig** die übersprungenen Elemente zurück.

### Der Textfluss {#the-text-stream}

Die Farbe des Balkens neben einem Element und seines Rahmens auf der Seite sagt, was damit geschieht: Grün wird gelesen, Rot wird übersprungen (der Text ist durchgestrichen), Orange wurde von Hand geändert, Blau ist ausgewählt. Die Filter **Alle**, **Übersprungen** und **Geändert** zeigen nur einen Teil der Elemente.

*Speziell* kennzeichnet Elemente, die nicht zum laufenden Text gehören, zum Beispiel *Seite 1* am Anfang jeder Seite. Sie werden übersprungen, bis sie ausdrücklich zum Lesen freigegeben werden.

| Ziel | So geht es |
| --- | --- |
| Elemente überspringen | Auswählen und **Delete** drücken oder in der Symbolleiste auf den durchgestrichenen Lautsprecher klicken |
| Übersprungene Elemente wieder lesen | Auswählen und **Shift+Delete** drücken oder auf den Lautsprecher klicken |
| Korrigieren, wie etwas gelesen wird – eine Abkürzung, eine Zahl, ein Name | Ein Element auswählen und rechts unter **Ausgewähltes Element** den Text ändern. Nur die Sprache ändert sich, nicht das Dokument |
| Den ursprünglichen Text zurückholen | Über dem Text auf **Wiederherstellen** klicken |
| Die Reihenfolge ändern | Elemente auswählen und **Alt+Up** oder **Alt+Down** drücken oder in der Symbolleiste auf die Pfeile klicken |
| Mit dem Dokument neu beginnen | Auf **Neu aufbauen** klicken. Die Änderungen gehen verloren, darum fragt das Werkzeug zuerst |

Ein Rechtsklick auf die Liste bietet die gleichen Befehle.

### Viele Elemente auf einmal auswählen {#select-many-items-at-once}

Ein Element in der Liste oder auf der Seite anklicken; mit gedrückter Taste **Ctrl** kommen weitere dazu, mit **Shift** wird in der Liste eine ganze Reihe ausgewählt; **Ctrl+A** wählt in der Liste alles aus. Das Menü **Auswählen** in der Symbolleiste findet Elemente automatisch:

| Auswahl | Was ausgewählt wird | Beispiel |
| --- | --- | --- |
| **Nach Rechteck** | Elemente, die ganz in einem auf der Seite gezeichneten Rechteck liegen | Eine Randnotiz |
| **Nach enthaltenem Text** | Elemente mit dem eingetippten Text; Gross- und Kleinschreibung zählt | *Vertraulich* in der Fusszeile jeder Seite |
| **Nach regulärem Ausdruck** | Elemente, die zu einem Muster passen | `^\s*\d+\s*$` findet Elemente, die nur aus einer Zahl bestehen |
| **Nach Seitenliste** | Elemente auf den eingetippten Seiten | `1-4, 120-` für das Inhaltsverzeichnis und das Register |

Dann **Delete** drücken, um alle zu überspringen. So lassen sich auch nur einzelne Kapitel lesen: die nicht gewünschten Seiten auswählen und überspringen.

**Synchronisieren** legt fest, ob ein Klick in der Liste die Seite des Elements zeigt (**Liste zu Seite**) und ob ein Klick auf der Seite das Element in der Liste zeigt (**Seite zu Liste**). Am Anfang ist beides eingeschaltet.

### Lesereihenfolge {#reading-order}

**Reihenfolge** in der Symbolleiste bestimmt, in welcher Reihenfolge der Text zusammengesetzt wird:

| Reihenfolge | Was sie macht |
| --- | --- |
| **Auto** (Standard) | **Struktur**, wenn das Dokument Tags hat; sonst **Layout** |
| **Layout** | Textblöcke, wie sie auf der Seite angeordnet sind |
| **Inhaltsstream** | Die Reihenfolge, in der der Text in der Datei steht |
| **Struktur** | Folgt den Tags eines Dokuments mit Tags – der verborgenen Beschreibung seiner Überschriften und Absätze |

Eine neue Reihenfolge liest das Dokument neu ein. Übersprungene, bearbeitete und verschobene Elemente gehen verloren, darum fragt das Werkzeug zuerst. **Rückgängig** holt sie zurück.

### Stimme, Tempo und Lautstärke {#voice-speed-and-volume}

- **Tempo** geht von 50 % bis 200 % des normalen Tempos, **Lautstärke** von 0 bis 100 %. Beides gehört zu diesem Werkzeug und ändert «Vorlesen» nicht.
- Die Stimmen kommen von Windows. Um eine hinzuzufügen, in Windows **Einstellungen › Zeit und Sprache › Spracherkennung** öffnen, danach das Werkzeug neu öffnen.
- Ein Teil eines Dokuments mit Tags, der in einer anderen Sprache geschrieben ist, wird mit einer Stimme dieser Sprache gelesen, wenn Windows eine hat.

### Dokumente mit Tags {#tagged-documents}

Die Tags eines Dokuments verraten mehr als der Text, und das Werkzeug nutzt das: Ein als Bild gezeichnetes Wort wird über **Tatsächlicher Text** gelesen, eine Abkürzung über **Erweiterte Form**, ein Bild ohne Text über **Alternative Beschreibung**. Kopfzeilen und Seitenzahlen, die als Verzierung markiert sind, werden übersprungen; sollen sie zu hören sein, zum Lesen markieren.

### Die Datei {#the-file}

Das Hörbuch ist eine WAV-Datei, die jedes Abspielprogramm wiedergeben kann. Sie ist gross: Eine Stunde Sprache braucht etwa 115 MB. Für das Handy mit einem Audioprogramm in MP3 umwandeln. Zwischen zwei Elementen gibt es eine kurze Pause, zwischen zwei Seiten eine längere.

Eine WAV-Datei fasst höchstens 4 GB. Ein längeres Buch in Teilen erstellen und jedes Mal andere Seiten überspringen.

Die geschätzte Dauer und Grösse ergeben sich aus der Anzahl Zeichen und dem Tempo; die wirkliche Dauer hängt von der Stimme ab.

### Stoppen oder verlassen {#stop-or-leave}

**Stopp** oder **Esc** beendet das Lesen und behält nichts. Wird das Werkzeug mit übersprungenen, bearbeiteten oder verschobenen Elementen verlassen, fragt es zuerst: **Weiter bearbeiten** kehrt zurück, **Änderungen verwerfen** verlässt das Werkzeug.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| *Keine Stimme verfügbar* | Windows hat keine Stimme. Auf **Spracheinstellungen öffnen** klicken, eine hinzufügen und das Werkzeug neu öffnen. Unter Linux und macOS kann das Werkzeug noch keine Hörbücher erstellen; dort [Vorlesen](/help/read-aloud) verwenden |
| *Dieses Dokument hat keinen Text zum Vorlesen.* | Das Dokument ist ein Scan. Zuerst [Text erkennen](/help/tool-convert-ocr) ausführen. Ist die Reihenfolge **Struktur** gewählt, **Auto** wählen: Das Dokument hat vielleicht keine Tags |
| **Hörbuch erstellen** ist grau | Der Text wird noch eingelesen, alle Elemente sind übersprungen oder es gibt keine Stimme |
| Der Text wird in einer falschen Sprache gelesen | Eine Stimme in der Sprache des Dokuments wählen |
| Eine Frage nach dem Besitzerpasswort | Der Autor erlaubt das Kopieren des Inhalts nicht, siehe [Wenn ein Werkzeug das Dokument ablehnt](/help/tools#when-a-tool-refuses-the-document) |

### Befehlszeile {#command-line}

PdfTool erstellt das gleiche Hörbuch:

```
pdftool audio-book-voices
pdftool audio-book --voice-lang-code en --voice-rate 0.2 --output book.wav input.pdf
pdftool audio-book --text-analysis-alg structure --say-struct-act-text --overwrite input.pdf
```

`--overwrite` ersetzt eine vorhandene Datei; ohne diese Option wird eine vorhandene Datei nie ersetzt.

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
