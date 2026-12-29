---
title: Seiten drehen
category: tools
order: 10
summary: Die Seiten eines Dokuments in der Datei drehen.
keywords: seiten, drehen, pdf drehen, eine seite drehen, wenden, ausrichtung, querformat, hochformat, auf dem kopf, seitlich, 90 grad, 180 grad, scan liegt auf der seite, scan korrigieren, drehung zurücksetzen, pages, rotate, rotate pdf, rotate one page, turn, orientation, landscape, portrait, upside down, sideways, 90 degrees, 180 degrees, scan on its side, fix a scan, reset rotation
related: /tools/pages.rotate, /help/tools
---
«Seiten drehen» dreht Seiten des Dokuments in Schritten von 90°, und die Drehung wird in der Datei gespeichert: Alle, die sie öffnen, sehen die Seiten gedreht. Um nur die Anzeige auf dem eigenen Bildschirm zu drehen, stattdessen **Nach links drehen** und **Nach rechts drehen** im Bereich **Ansicht** der Symbolleiste verwenden; das wird nicht gespeichert.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Seiten drehen** wählen. Oder **Ctrl+K** drücken, *seiten drehen* tippen und auf der Seite des Werkzeugs das Dokument wählen. In der Mitte des Fensters sind alle Seiten des Dokuments zu sehen.
2. Auf die Seiten klicken, die gedreht werden sollen. Eine ausgewählte Seite hat einen blauen Rahmen; nochmals klicken, um sie herauszunehmen. Das Werkzeug beginnt mit den Seiten, die in den **Miniaturen** der Seitenleiste ausgewählt sind, sonst mit der zuletzt angezeigten Seite – auf eine Seite klicken, die bleiben soll, wie sie ist. Die Seiten lassen sich auch links unter **Zu drehende Seiten** wählen: **Alle**, **Aktuelle**, **Auswahl** oder ein **Bereich** wie `1-3, 8` (siehe [Seiten wählen](/help/tools#choose-pages)).
3. In der Symbolleiste auf **Nach links drehen**, **Nach rechts drehen** oder **180° drehen** klicken. Die Vorschau dreht die Seiten sofort und zeigt sie so, wie sie gespeichert werden. Nochmals klicken, um sie einen Schritt weiter zu drehen.
4. Um andere Seiten anders zu drehen, jetzt diese auswählen und wieder auf einen Knopf klicken. Die vorher gedrehten Seiten behalten ihre Drehung; **Ausstehende Drehung** links listet alle auf.
5. Auf **… Seiten drehen** klicken (oder **Ctrl+Enter** drücken). Bis hierher hat sich das Dokument nicht geändert.
6. Wählen, was mit dem Ergebnis geschieht: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Nach **In diesem Tab behalten** das Dokument mit **Ctrl+S** speichern.

> [!TIP] Ein Scan, in dem einige Seiten auf der Seite liegen
> Unter **Zu drehende Seiten** **Alle** wählen und **Querformat** anhaken: Genau die liegenden Seiten sind ausgewählt. Ein Klick auf **Nach links drehen** oder **Nach rechts drehen** korrigiert den ganzen Scan.

### Die Knöpfe {#the-buttons}

| Knopf | Was er bewirkt |
| --- | --- |
| **Nach links drehen** | Dreht die ausgewählten Seiten um 90° gegen den Uhrzeigersinn |
| **Nach rechts drehen** | Dreht die ausgewählten Seiten um 90° im Uhrzeigersinn |
| **180° drehen** | Stellt die ausgewählten Seiten auf den Kopf |
| **Drehung zurücksetzen** | Setzt die in der Datei gespeicherte Drehung auf 0, auch eine, die die Seite schon vorher hatte. Ein Scan, dessen Bild selbst auf der Seite liegt, bleibt so liegen; ihn mit den anderen Knöpfen drehen |
| **Miniaturen** | Die Grösse der Seiten in der Vorschau: **Klein**, **Mittel** oder **Gross** |
| **Rückgängig** unter **Ausstehende Drehung** | Diese Seite bleibt, wie sie ist |

**Rückgängig** und **Wiederholen** in der Symbolleiste gehen durch die einzelnen Schritte, solange das Werkzeug geöffnet ist. **Abbrechen** oder **Esc** schliesst das Werkzeug; sind schon Seiten gedreht, kommt zuerst eine Frage.

### Eine Seite schnell drehen {#turn-one-page-quickly}

Für eine oder zwei Seiten braucht es das Werkzeug nicht: sie in den **Miniaturen** der Seitenleiste auswählen, mit rechts darauf klicken und **Nach links drehen** oder **Nach rechts drehen** wählen. Das Dokument ändert sich sofort, **Ctrl+Z** nimmt es zurück, **Ctrl+S** speichert es.

### Tastatur und Maus in der Vorschau {#keyboard-and-mouse-in-the-preview}

| Eingabe | Was sie bewirkt |
| --- | --- |
| Klick oder Leertaste auf der Seite mit dem Fokus | Wählt die Seite aus oder nimmt sie heraus |
| Shift+Klick oder Shift+Leertaste | Nimmt alle Seiten zwischen der vorher angeklickten und dieser Seite dazu |
| Pfeiltasten | Bewegen den Fokus zwischen den Seiten |

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Es ändert sich nur die Drehung der gedrehten Seiten. Text, Kommentare und Formularfelder drehen sich mit ihrer Seite.
- Der von [Text erkennen](/help/tool-convert-ocr) erkannte Text bleibt: Suchen und Kopieren funktionieren auch nach dem Drehen.
- Ein signiertes Dokument bleibt signiert: Die Drehung wird hinter dem signierten Teil der Datei angefügt. Die Signatur zeigt dann, dass das Dokument nach dem Signieren geändert wurde.
- Ein zertifiziertes Dokument lässt sich nur als Kopie ohne seine Signaturen speichern, siehe [Wenn nur eine Kopie gespeichert werden kann](/help/tools#when-only-a-copy-can-be-saved).

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| Die Knöpfe zum Drehen sind grau | Es ist keine Seite ausgewählt (*Keine Seiten ausgewählt*). In der Vorschau auf eine Seite klicken; ein leeres Feld **Bereich** wählt keine Seite aus |
| **Seiten drehen** ist grau | Es ist noch keine Seite gedreht, oder die Drehungen haben wieder die ursprüngliche Lage ergeben. Seiten auswählen und auf einen Knopf zum Drehen klicken |
| **Besitzerpasswort für …** | Der Autor erlaubt das Drehen der Seiten nicht. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
| Das Werkzeug lässt sich nicht öffnen | Das Dokument ist gesperrt, zuerst entsperren. Siehe [Das Dokument ist gesperrt](/help/tools#the-document-is-locked) |

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools). Verschiebt oder löscht ein Assistent Seiten, während das Werkzeug geöffnet ist, bleiben die eigenen Drehungen bei ihren Seiten.
