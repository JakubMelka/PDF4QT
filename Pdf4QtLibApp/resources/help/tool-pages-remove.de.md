---
title: Seiten löschen
category: tools
order: 20
summary: Seiten aus einem Dokument löschen, samt allem, was auf sie verweist.
keywords: seiten, löschen, entfernen, seiten löschen, seite löschen, seite entfernen, verwerfen, seiten weglassen, papierkorb, leere seiten, unerwünschte seiten, pages, remove, delete, delete pages, delete a page, erase page, discard, drop pages, trash, blank pages, unwanted pages
related: /tools/pages.remove, /tools/pages.extract, /help/tools
---
«Seiten löschen» löscht Seiten aus dem Dokument. Die Lesezeichen, Links und Formularfelder, die zu ihnen führen, werden ebenfalls entfernt, damit nichts auf eine Seite zeigt, die es nicht mehr gibt. Um die Seiten vorher in einer anderen Datei zu speichern, [Seiten herauslösen](/help/tool-pages-extract) verwenden.

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Seiten löschen** wählen. Oder **Ctrl+K** drücken, *seiten löschen* tippen und auf der Seite des Werkzeugs das Dokument wählen. Die Mitte des Fensters zeigt alle Seiten des Dokuments.
2. Kontrollieren, was schon markiert ist: Das Werkzeug beginnt mit den Seiten, die in den **Miniaturen** der Seitenleiste ausgewählt sind, sonst mit **der zuletzt gezeigten Seite**. Eine markierte Seite ist abgeblendet und hat ein Papierkorb-Symbol und den Text *wird entfernt*.
3. Jede Seite anklicken, die weg soll. Eine markierte Seite nochmals anklicken, um sie zu behalten. Die Seiten lassen sich auch links unter **Zu entfernende Seiten** wählen, zum Beispiel **Bereich** mit `4-6, 20` (siehe [Seiten wählen](/help/tools#choose-pages)).
4. **Zum Entfernen markiert** links und **Zusammenfassung** rechts kontrollieren: Dort steht, welche Seiten verschwinden und wie viele bleiben. Die markierten Seiten bleiben bis zur Bestätigung sichtbar.
5. Auf **… Seiten entfernen** klicken (oder **Ctrl+Enter** drücken). Bis hierher hat sich das Dokument nicht geändert.
6. Wählen, was mit dem Ergebnis geschieht: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Nach **In diesem Tab behalten** das Dokument mit **Ctrl+S** speichern.

Nach **In diesem Tab behalten** holt **Rückgängig** (Ctrl+Z) die Seiten zurück, bis das Dokument geschlossen wird.

> [!TIP] Jede zweite Seite löschen
> Unter **Zu entfernende Seiten** **Alle** wählen und **Gerade Seiten** oder **Ungerade Seiten** anhaken, zum Beispiel um die leeren Rückseiten aus einem Scan zu nehmen.

### Die Knöpfe {#the-buttons}

| Knopf | Wirkung |
| --- | --- |
| **Alle Seiten behalten** | Hebt die Markierung aller Seiten auf |
| **Beibehalten** in **Zum Entfernen markiert** | Hebt die Markierung dieser Seite auf |
| **Miniaturen** | Die Grösse der Seiten in der Vorschau: **Klein**, **Mittel** oder **Gross** |

**Rückgängig** und **Wiederholen** in der Symbolleiste gehen durch die einzelnen Schritte, solange das Werkzeug offen ist. **Abbrechen** oder **Esc** schliesst das Werkzeug und entfernt nichts.

### Tastatur und Maus in der Vorschau {#keyboard-and-mouse-in-the-preview}

| Eingabe | Wirkung |
| --- | --- |
| Klick, oder Leertaste auf der Seite mit dem Fokus | Markiert die Seite oder behält sie |
| Shift+Klick, oder Shift+Leertaste | Markiert alle Seiten zwischen der vorher angeklickten und dieser Seite |
| Delete | Markiert die Seite mit dem Fokus |
| Pfeiltasten | Bewegen den Fokus zwischen den Seiten |

### Was sonst noch entfernt wird {#what-else-is-removed}

| Teil des Dokuments | Was geschieht |
| --- | --- |
| Lesezeichen (Gliederung) | Ein Lesezeichen, das zu einer entfernten Seite führt, wird entfernt. Bleiben Lesezeichen darunter bestehen, bleibt es als deren Überschrift, ohne Ziel |
| Links | Ein Link zu einer entfernten Seite wird entfernt; ein Knopf bleibt, aber ohne seine Aktion |
| Benannte Ziele (Stellen, auf die andere Dateien verlinken können) | Die Namen der entfernten Seiten werden entfernt |
| Formularfelder | Ein Feld, das nur auf entfernten Seiten war, wird entfernt, auch ein Signaturfeld |
| Ebenen | Eine Ebene, die nur von den entfernten Seiten verwendet wird, wird entfernt |
| Seitenbezeichnungen | Jede verbleibende Seite behält ihre Bezeichnung («iii» bleibt «iii») |
| Tags für die Barrierefreiheit, Artikelverkettungen, die Aktion beim Öffnen des Dokuments | Werden aus dem ganzen Dokument entfernt. Ein als PDF/UA oder PDF/A gekennzeichnetes Dokument verliert die Kennzeichnung, und das Ergebnis weist darauf hin |

Der mit [Text erkennen](/help/tool-convert-ocr) erkannte Text bleibt auf den verbleibenden Seiten.

### Signierte Dokumente {#signed-documents}

- Ist eine Signatur auf einer Seite, die bleibt, wird die Änderung hinter dem signierten Teil der Datei gespeichert, und die Signatur bleibt erhalten. **Die entfernten Seiten sind dann weiterhin in der Datei enthalten**, in ihrer signierten Fassung. Darf sie niemand sehen, **Seiten herauslösen** für die Seiten verwenden, die bleiben sollen: Das erstellt eine neue Datei ohne die anderen.
- Wird die letzte signierte Seite entfernt, wird die Datei neu geschrieben, und die entfernten Seiten sind daraus verschwunden.
- Ein zertifiziertes Dokument lässt sich nur als Kopie ohne seine Signaturen speichern, siehe [Wenn nur eine Kopie gespeichert werden kann](/help/tools#when-only-a-copy-can-be-saved).

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Anzeige | Abhilfe |
| --- | --- |
| *Alle Seiten sind ausgewählt* | Ein Dokument muss mindestens eine Seite behalten. Eine Seite anklicken, die bleiben soll, oder das Dokument schliessen, wenn es nicht gebraucht wird |
| **Seiten löschen** ist grau | Keine Seite ist markiert. In der Vorschau auf eine Seite klicken; ein leeres Feld **Bereich** wählt keine Seite aus |
| **Besitzerpasswort für …** | Der Autor erlaubt das Entfernen der Seiten nicht. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
| Das Werkzeug lässt sich nicht öffnen | Das Dokument ist gesperrt, zuerst entsperren. Siehe [Das Dokument ist gesperrt](/help/tools#the-document-is-locked) |

Verschiebt oder entfernt ein KI-Assistent Seiten, während das Werkzeug offen ist, bleiben die Markierungen bei ihren Seiten.
