---
title: Seiten zuschneiden
category: tools
order: 22
summary: Ränder von Seiten abschneiden oder einen abgeschnittenen Teil zurückholen.
keywords: zuschneiden, beschneiden, abschneiden, ränder, ränder abschneiden, kanten abschneiden, zuschnittrahmen, zuschnitt entfernen, zuschnitt rückgängig, sichtbarer bereich, weisse ränder, weisse ränder entfernen, schwarze ränder eines scans, crop, trim, cut, margins, cut margins, cut edges, crop box, remove crop, undo crop, visible area, white margins, remove white margins, black edges of a scan
related: /tools/pages.crop, /tools/pages.resize, /help/tools
---
«Seiten zuschneiden» schneidet die Ränder von Seiten ab, zum Beispiel breite weisse Ränder oder den dunklen Rand eines Scans. Der abgeschnittene Teil ist nur ausgeblendet: Er bleibt in der Datei, und **Zuschnitt entfernen** holt ihn zurück. Um Inhalt endgültig zu löschen, [Inhalt schwärzen](/help/tool-protect-redact) verwenden; um die Seiten auf eine andere Papiergrösse zu bringen, [Seitengrösse ändern](/help/tool-pages-resize).

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Seiten zuschneiden** wählen. Oder **Ctrl+K** drücken, *zuschneiden* tippen und auf der Seite des Werkzeugs das Dokument wählen. In der Mitte steht die zuletzt angezeigte Seite; der helle Teil bleibt, der dunkle Teil wird ausgeblendet.
2. Links **Zuzuschneidende Seiten** prüfen. Das Werkzeug beginnt mit **Alle** oder mit den in den **Miniaturen** ausgewählten Seiten, wenn dort zwei oder mehr ausgewählt sind. Um nur die angezeigte Seite zuzuschneiden, auf **Aktuelle** klicken (siehe [Seiten wählen](/help/tools#choose-pages)).
3. Den Zuschnitt auf eine dieser Arten festlegen:
   - Auf allen Seiten der gleiche Streifen: in der Symbolleiste **Zuschnitt: Gleiche Ränder** lassen und rechts den **Rand** eintippen.
   - Ein eigener Bereich: den Rahmen in der Vorschau ziehen oder ihn an den Griffen kleiner oder grösser ziehen. Das Werkzeug wechselt zu **Zuschnitt: Eigener Rahmen**.
   - Genaue Zahlen: in der Symbolleiste im Menü **Zuschnitt** den Eintrag **Eigener Rahmen** wählen und rechts **Links**, **Oben**, **Breite** und **Höhe** eintippen. **Links** und **Oben** sind die Abstände des Rahmens von der linken und von der oberen Kante der Seite.
4. Links andere Miniaturen anklicken und prüfen, ob der Zuschnitt zu diesen Seiten passt. Ein Klick dort zeigt nur die Seite, er ändert nicht, welche Seiten zugeschnitten werden.
5. **Ergebnis** rechts nennt die Grösse der Seite jetzt und nach dem Zuschnitt. Auf **… Seiten zuschneiden** klicken (oder **Ctrl+Enter** drücken). Bis hierher hat sich das Dokument nicht geändert.
6. Wählen, was mit dem Ergebnis geschehen soll: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Nach **In diesem Tab behalten** das Dokument mit **Ctrl+S** speichern.

### Die Einstellungen {#the-settings}

| Einstellung | Was sie macht | Standard |
| --- | --- | --- |
| **Zuschnitt** | **Gleiche Ränder** schneidet auf allen vier Seiten den gleichen Streifen ab, **Eigener Rahmen** behält den gezeichneten oder eingetippten Rahmen | Gleiche Ränder |
| **Rand** | Die Breite des Streifens | 10 mm |
| **Links**, **Oben**, **Breite**, **Höhe** | Die Position und die Grösse des Rahmens | 20, 25, 170 und 240 mm |
| **Zuschnitt entfernen** | Zeigt wieder die ganze Seite, siehe unten | aus |
| **Ganz**, **100 %** | Der Zoom der Vorschau | Ganz |

Alle Werte sind in Millimetern und werden auf der Seite gemessen, wie sie angezeigt wird, auch wenn sie gedreht oder schon zugeschnitten ist: Ein weiterer Zuschnitt schneidet von dem Teil ab, der jetzt sichtbar ist.

Haben die Seiten verschiedene Grössen, weist ein Hinweis darauf hin. **Gleiche Ränder** schneidet von jeder Seite den gleichen Streifen ab. **Eigener Rahmen** schneidet von den anderen Seiten die gleichen Streifen ab wie von der Seite in der Vorschau, darum sind die Rahmen grösserer Seiten grösser.

### Den ausgeblendeten Teil zurückholen {#bring-the-hidden-part-back}

1. Unter **Zuzuschneidende Seiten** die Seiten wählen.
2. In der Symbolleiste auf **Zuschnitt entfernen** klicken. Die Vorschau zeigt die ganze Seite, eine gestrichelte Linie zeigt den Zuschnitt, der entfernt wird.
3. Auf **Zuschnitt von … Seiten entfernen** klicken.

Das funktioniert bei jedem Zuschnitt, auch wenn er mit einem anderen Programm gemacht wurde. Ein weiterer Klick auf **Zuschnitt entfernen** kehrt zum Zuschneiden zurück.

### Tastatur und Maus in der Vorschau {#keyboard-and-mouse-in-the-preview}

| Eingabe | Was sie macht |
| --- | --- |
| Im Rahmen ziehen | Verschiebt den Rahmen |
| An einem Griff ziehen | Verschiebt eine Seite oder eine Ecke |
| Pfeiltasten | Verschieben den Rahmen um einen kleinen Schritt (1 Punkt, etwa 0.35 mm) |
| Shift+Pfeiltasten | Ändern die Breite und die Höhe |
| Ctrl mit den Pfeiltasten | Zehnmal grössere Schritte |

Zuerst den Rahmen anklicken, damit die Tasten für ihn gelten.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Nur der sichtbare Bereich jeder Seite ändert sich (ihr *Zuschnittrahmen*). Der Inhalt, die Kommentare, die Formularfelder und die Lesezeichen bleiben. Die Datei wird nicht kleiner.
- **Wer den Zuschnitt entfernt, kann das Abgeschnittene lesen.** Darum nicht verwenden, um Geheimes zu verbergen.
- Die Rahmen für die Druckerei (Beschnitt-, Endformat- und Objektrahmen) folgen dem Zuschnitt auf Seiten, die sie nicht festlegen; wo die Seite sie festlegt, bleiben sie, wie sie sind.
- Ein signiertes Dokument bleibt signiert: Die Änderung wird hinter dem signierten Teil der Datei gespeichert. Ein zertifiziertes Dokument lässt sich nur als Kopie ohne seine Signaturen speichern, siehe [Wenn nur eine Kopie gespeichert werden kann](/help/tools#when-only-a-copy-can-be-saved).

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| *Der Zuschnittrahmen ist breiter als die Seite* oder *höher als die Seite* | Der Text darunter nennt den grössten Wert, der passt. Eine kleinere **Breite** oder **Höhe** eintippen oder den Rahmen verschieben |
| *Der Zuschnitt lässt nichts von den Seiten übrig* | Der Rand ist zu gross für die genannten Seiten. Einen kleineren eintippen oder diese Seiten aus **Zuzuschneidende Seiten** herausnehmen |
| **Seiten zuschneiden** ist grau | Es ist keine Seite ausgewählt, oder der Zuschnitt passt nicht; der rote Hinweis rechts sagt, warum |
| *Die Seiten haben diesen Zuschnitt bereits.* oder *Die Seiten haben keinen Zuschnitt.* | Es gibt nichts zu ändern |
| **Besitzerpasswort für …** | Der Autor erlaubt keine Änderungen am Dokument. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
