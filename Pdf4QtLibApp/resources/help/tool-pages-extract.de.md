---
title: Seiten herauslösen
category: tools
order: 14
summary: Seiten in ein neues Dokument kopieren oder jede Seite in eine eigene Datei.
keywords: seiten herauslösen, seiten extrahieren, seiten exportieren, seiten speichern, eine seite speichern, seiten in ein neues dokument kopieren, ausgewählte seiten, seitenbereich, eine datei pro seite, neues dokument, teil eines dokuments, extract pages, export pages, save pages, save one page, copy pages to a new document, selected pages, page range, one file per page, new document, part of a document
related: /tools/pages.extract, /tools/pages.split, /tools/pages.remove, /help/tools
---
«Seiten herauslösen» kopiert die gewählten Seiten in ein neues PDF oder jede davon in eine eigene Datei. Das geöffnete Dokument wird nicht geändert, darum funktioniert das Werkzeug auch mit einem gesperrten Dokument. Um ein ganzes Dokument in Teile zu zerlegen, [Aufteilen](/help/tool-pages-split) verwenden; um Seiten zu löschen, [Seiten löschen](/help/tool-pages-remove).

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Seiten herauslösen** wählen. Oder **Ctrl+K** drücken, *seiten herauslösen* tippen und auf der Seite des Werkzeugs das Dokument wählen. Der linke Bereich zeigt die Seiten des Dokuments, die Mitte zeigt nur die Seiten des neuen.
2. Links auf die Miniaturen klicken, um Seiten hinzuzufügen oder herauszunehmen; die Seiten mit blauem Rahmen werden herausgelöst. Das Werkzeug beginnt mit den Seiten, die in den **Miniaturen** der Seitenleiste ausgewählt sind, sonst mit der zuletzt angezeigten Seite. Die Seiten lassen sich auch eintippen: unter **Zu extrahierende Seiten** auf **Bereich** klicken und zum Beispiel `2-5, 9` tippen (siehe [Seiten wählen](/help/tools#choose-pages)).
3. Die Vorschau prüfen: Bei jeder Seite steht, woher sie kommt, zum Beispiel *von Seite 8*.
4. In der Symbolleiste **Ausgabe** wählen: **Eine Datei** für ein einziges neues Dokument oder **Eine Datei pro Seite**.
5. Auf **… Seiten extrahieren** klicken (oder **Ctrl+Enter** drücken).
6. Bei **Eine Datei** entweder **In neuem Tab öffnen** wählen – das neue Dokument ist dann noch nicht gespeichert – oder **Als Datei speichern**, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Bei **Eine Datei pro Seite** werden die Dateien sofort in den Ordner geschrieben; **Ordner öffnen** zeigt sie.

Das neue Dokument hat die Seiten immer in der Reihenfolge des Originals, auch bei der Eingabe `9, 2-5`. Um die Reihenfolge zu ändern, [Seiten verwalten](/help/tool-pages-manage) verwenden.

### Eine Datei pro Seite {#one-file-per-page}

Bei dieser Ausgabe erscheint rechts der Bereich **Ausgabedateien**:

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| **Ordner** | Wohin die Dateien kommen; **Durchsuchen…** wählt den Ordner | Der Ordner des Dokuments |
| **Dateiname** | Das Muster der Namen. `{source_base}` ist der Name des Dokuments, `@` die Seitenzahl. Aus *Report.pdf* wird also `Report_p2.pdf`, `Report_p3.pdf`, … Das Feld darunter zeigt den ersten und den letzten Namen | `{source_base}_p@` |
| **Vorhandene Dateien** | Was geschieht, wenn es schon eine Datei mit gleichem Namen gibt: **Fragen**, **Überschreiben**, **Überspringen** oder **Umbenennen** | Fragen |

**Namensplatzhalter** listet alles auf, was im Namen stehen kann. Mehr über den Ordner, die Namen und die vorhandenen Dateien steht unter [Werkzeuge, die mehrere Dateien schreiben](/help/tools#tools-that-write-more-files).

### Tastatur und Maus {#keyboard-and-mouse}

| Eingabe | Was sie bewirkt |
| --- | --- |
| Links auf eine Miniatur klicken | Nimmt die Seite dazu oder heraus |
| Shift+Klick auf eine Miniatur | Nimmt alle Seiten zwischen der vorher angeklickten und dieser dazu |
| Delete auf einer Seite in der Vorschau | Nimmt die Seite heraus (zuerst auf die Seite klicken) |
| Pfeiltasten in der Vorschau | Gehen zu einer anderen Seite |

### Was die neuen Dateien behalten {#what-the-new-files-keep}

- Text, Bilder, Kommentare, Links, Formularfelder und Seitenbezeichnungen der Seiten werden unverändert kopiert.
- Digitale Signaturen werden entfernt, weil sie in einer neuen Datei nicht gültig wären. Die Signaturfelder bleiben leer.
- Tags für die Barrierefreiheit werden entfernt, wenn nur ein Teil der Seiten übernommen wird, und das Ergebnis weist darauf hin.
- Die neuen Dateien sind nicht mit einem Passwort geschützt. Bei Bedarf [Mit Passwort schützen](/help/tool-protect-password) darauf anwenden.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| *Noch nichts zu extrahieren* | Es ist keine Seite gewählt. Links auf eine Miniatur klicken |
| **… Dateien extrahieren** ist grau | Zwei Dateien bekämen denselben Namen. Bei **Dateiname** ein `@` einsetzen |
| **Besitzerpasswort für …** | Der Autor schränkt das Drucken, Kopieren oder Ändern des Dokuments ein, und die neuen Dateien würden die Einschränkung nicht behalten. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
