---
title: Seiten einfügen
category: tools
order: 16
summary: Seiten anderer Dateien, Bilder oder leere Seiten in ein Dokument einfügen oder seine Seiten ersetzen.
keywords: seiten einfügen, seiten hinzufügen, seiten anhängen, leere seiten, leere seite, leere seite hinzufügen, seiten ersetzen, seite ersetzen, seiten importieren, seitenbereich, position, pdf einfügen, pdf zu pdf hinzufügen, insert pages, add pages, append pages, blank pages, empty page, add an empty page, replace pages, replace a page, import pages, page range, insert pdf, add pdf to pdf
related: /tools/pages.insert, /tools/pages.add-image, /tools/pages.merge, /help/tools
---
«Seiten einfügen» fügt Seiten anderer PDF-Dateien, Bilder oder leere Seiten an der gewählten Stelle in das geöffnete Dokument ein oder ersetzt einige seiner Seiten. Das Dokument behält seine Lesezeichen, Formularfelder, Signaturen und sein Passwort. Um aus mehreren Dateien ein neues Dokument zu machen, [Zusammenfügen](/help/tool-pages-merge) verwenden; um Grösse und Ränder einer Seite mit Bild zu wählen, [Bild als Seite einfügen](/help/tool-pages-add-image).

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, das die Seiten erhalten soll, in der Symbolleiste auf **Werkzeuge** klicken und **Seiten einfügen** wählen. Oder **Ctrl+K** drücken, *seiten einfügen* tippen und das Dokument auf der Seite des Werkzeugs wählen.
2. In der Symbolleiste auf **Hinzufügen** klicken und wählen, was eingefügt wird, oder Dateien irgendwo auf das Werkzeug ziehen:
   - **PDF-Dateien** und **Bilder** wählen Dateien vom Datenträger,
   - **Leere Seiten** fügt eine leere Seite hinzu,
   - **Bild einfügen** fügt das kopierte Bild hinzu,
   - **Offene Dokumente** listet die Dokumente in anderen Tabs auf. Ein Dokument mit ungespeicherten Änderungen wird so verwendet, wie es jetzt ist.
3. Die Stelle wählen. **Einfügeposition** links zeigt die Seiten des Dokuments und eine blaue Linie dort, wo die neuen Seiten hinkommen; das Werkzeug beginnt hinter der zuletzt angezeigten Seite. Zwischen zwei andere Seiten klicken, um die Linie zu verschieben, oder in der Symbolleiste unter **Position** den Eintrag **Am Anfang** oder **Am Ende** wählen.
4. Die Seiten wählen. Jede Quelle hat in der Mitte ihre Karte: Seiten mit blauem Rahmen werden eingefügt, die abgeblendeten nicht. Zu Beginn werden alle Seiten eingefügt, siehe [Nur einige Seiten einfügen](#insert-only-some-pages).
5. Rechts die **Zusammenfassung** prüfen, zum Beispiel *48 → 54 Seiten*, und auf **… Seiten einfügen** klicken (oder **Ctrl+Enter** drücken). Bis hierhin ist das Dokument unverändert.
6. Wählen, was mit dem Ergebnis geschieht: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Nach **In diesem Tab behalten** das Dokument mit **Ctrl+S** speichern.

Nach **In diesem Tab behalten** nimmt **Rückgängig** (Ctrl+Z) die neuen Seiten wieder heraus, solange das Dokument nicht geschlossen wird.

### Nur einige Seiten einfügen {#insert-only-some-pages}

Auf die Karte einer PDF-Quelle klicken. Im Bereich rechts **Seitenbereich** wählen und die Seiten eintippen. **Alle Seiten** stellt wieder auf die ganze Datei um.

| Eingabe | Eingefügte Seiten |
| --- | --- |
| `1-5, 7` | 1, 2, 3, 4, 5 und 7 |
| `10-` | Von Seite 10 bis zum Ende |
| `-3` | Die ersten drei Seiten |
| `9-7` | 9, 8 und 7, in dieser Reihenfolge |
| `odd`, `even` | Jede ungerade oder jede gerade Seite |
| `2, 2` | Seite 2 zweimal |

Stattdessen lassen sich die Seiten auch in der Karte anklicken. Der erste Klick nimmt nur diese Seite, weitere Klicks nehmen Seiten dazu oder wieder heraus. Die Seiten werden in der Reihenfolge eingefügt, in der sie angeklickt wurden.

### Leere Seiten einfügen {#insert-blank-pages}

**Hinzufügen › Leere Seiten** (Ctrl+Shift+I) fügt eine Seite hinzu, bei jeder Verwendung eine weitere. Im Bereich rechts lässt sich einstellen:

| Einstellung | Was sie macht | Standard |
| --- | --- | --- |
| **Anzahl** | Die Anzahl leerer Seiten, bis zu 10'000 | 1 |
| **Grösse** | **Als Seite …** hat die Grösse der Seite neben der Einfügestelle; sonst **A4**, **A3**, **A5**, **Letter** oder **Legal** wählen | Wie die Seite neben der Einfügestelle |
| **Ausrichtung** | **Hochformat** oder **Querformat** | Wie die Seite neben der Einfügestelle |

### Seiten ersetzen {#replace-pages}

1. Vor dem Öffnen des Werkzeugs die Seiten, die ersetzt werden sollen, in der Seitenleiste unter **Miniaturen** auswählen (für mehrere **Ctrl** gedrückt halten).
2. **Seiten einfügen** öffnen und die neuen Seiten hinzufügen.
3. Unter **Position** den Eintrag **Ausgewählte Seiten ersetzen** wählen. Die alten Seiten tragen links den Vermerk *ersetzt*.
4. Auf **Durch … Seiten ersetzen** klicken.

Die alten Seiten werden wie bei [Seiten löschen](/help/tool-pages-remove#what-else-is-removed) entfernt, samt den Lesezeichen und Links, die zu ihnen führen. Die Tags für die Barrierefreiheit werden dann aus dem ganzen Dokument entfernt.

### Mehr zu den Quellen {#more-about-the-sources}

- Die Quellen werden in der Reihenfolge eingefügt, in der sie hinzugefügt wurden. Um die Reihenfolge zu ändern, eine Quelle entfernen und nochmals hinzufügen; der Papierkorb in der Symbolleiste entfernt die ausgewählte Quelle.
- Eine Datei oder ein offenes Dokument kann nur einmal im Werkzeug sein.
- Ein Bild wird zu einer Seite in der Grösse der Seite neben der Einfügestelle, gedreht nach der Ausrichtung des Bilds, mit Rändern von 10 mm. Jede Seite einer TIFF-Datei wird zu einer Seite.
- **Miniaturen** in der Symbolleiste ändert die Grösse der Seiten in der Vorschau.

### Tastatur und Maus {#keyboard-and-mouse}

| Eingabe | Was sie macht |
| --- | --- |
| Ctrl+I | **PDF-Dateien** |
| Ctrl+Alt+I | **Bilder** |
| Ctrl+Shift+I | **Leere Seiten** |
| Ctrl+V | **Bild einfügen** |
| Dateien unter **Einfügeposition** zwischen zwei Seiten ziehen | Fügt sie hinzu und verschiebt die Linie dorthin. Am oberen oder unteren Rand halten, um zu blättern |
| Pfeiltasten unter **Einfügeposition** | Verschieben die Linie um eine Seite oder eine Reihe; Bild auf und Bild ab um einen Bildschirm, Home und End an den Anfang und ans Ende |
| Dieselben Tasten auf den Seiten der Quellen | Gehen zu einer anderen Seite, um einen Bildschirm weiter, zur ersten oder zur letzten Seite |

Die Tasten wirken auf den Teil, der zuletzt angeklickt wurde: zuerst zwischen zwei Seiten oder auf eine Seite einer Quelle klicken.

### Was mit dem Dokument geschieht {#what-happens-to-the-document}

| Teil | Was geschieht |
| --- | --- |
| Das eigene Dokument | Behält seine Lesezeichen, Links, Formularfelder, Ebenen, Anhänge, Seitenbezeichnungen und Einstellungen |
| Signaturen | Ein signiertes Dokument bleibt signiert: Die neuen Seiten werden hinter dem signierten Teil der Datei angefügt. Eine Signatur auf einer eingefügten Seite wird entfernt, ihr Feld bleibt leer |
| Zertifiziertes Dokument | Lässt sich nur als Kopie ohne seine Signaturen speichern, siehe [Wenn nur eine Kopie gespeichert werden kann](/help/tools#when-only-a-copy-can-be-saved) |
| Passwort | Das Dokument bleibt mit seinem Passwort geschützt, samt den neuen Seiten |
| Lesezeichen der eingefügten Dateien | Werden nicht übernommen. Links zwischen den eingefügten Seiten funktionieren |
| Seitenbezeichnungen | Hat das Dokument Seitenbezeichnungen, erhält eine eingefügte Seite die Bezeichnung aus ihrer eigenen Datei oder ihre Seitenzahl. Sonst werden keine Bezeichnungen hinzugefügt |
| Formularfelder | Hat ein Feld einer eingefügten Datei denselben Namen wie ein Feld des Dokuments, wird es umbenannt, zum Beispiel in *Name_2* |
| Tags für die Barrierefreiheit | Werden zusammengeführt, wenn keine Seite ersetzt wird, das Dokument und jede eingefügte Datei Tags haben und die Dateien ganz eingefügt werden. Hat das Dokument Tags und können die neuen Seiten nicht dazukommen, meldet das Ergebnis *Eingefügte Seiten haben keine Tags* |
| PDF/A, PDF/UA, PDF/X | Das Dokument bleibt so deklariert; das Ergebnis meldet, dass die eingefügten Seiten nicht geprüft wurden |

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| **Seiten einfügen** ist grau | Es gibt nichts einzufügen, eine Datei wird noch gelesen oder eine Datei ist nicht verwendbar. Die Karten in der Mitte ansehen |
| *Passwort nötig* | In der Karte auf **Passwort eingeben** klicken und das Passwort der Datei eintippen, oder **Datei entfernen** |
| *Besitzerpasswort erforderlich* | Der Autor schränkt das Drucken, Kopieren oder Ändern der Datei ein, und das eigene Dokument würde das nicht beibehalten. Besitzerpasswort eingeben oder die Datei entfernen |
| *Seiten eingeben, zum Beispiel 1-5*, *Seite … ist nicht vorhanden* | Den Text unter **Seitenbereich** korrigieren |
| *Eine Quelle fügt mindestens eine Seite ein* | Die letzte Seite wurde herausgenommen. Stattdessen die Quelle mit dem Papierkorb entfernen |
| **Ausgewählte Seiten ersetzen** ist grau | Unter **Miniaturen** sind keine Seiten ausgewählt. Werkzeug schliessen, Seiten auswählen und das Werkzeug wieder öffnen |
| *Alle Seiten des Dokuments würden ersetzt* | Ein Dokument kann nicht alle Seiten in einem Schritt verlieren. Die Seiten am Anfang einfügen und die alten mit **Seiten löschen** entfernen |
| *Die … einzufügenden Seiten verwerfen?* beim Verlassen des Werkzeugs | Die hinzugefügten Quellen gingen verloren. **Weiter einfügen** führt zurück zum Werkzeug |
| **Besitzerpasswort für …** | Der Autor des Dokuments erlaubt das Einfügen von Seiten nicht. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
