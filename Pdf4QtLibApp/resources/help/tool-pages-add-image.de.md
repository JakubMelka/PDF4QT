---
title: Bild als Seite einfügen
category: tools
order: 17
summary: Bilder als neue Seiten in ein Dokument einfügen.
keywords: bild hinzufügen, foto hinzufügen, bild einfügen, foto einfügen, bild als seite, bildseite, fotoseite, seite scannen, jpg, png, tiff, seitengrösse, ränder, anker, einpassen, add image, add picture, insert image, insert photo, image as page, picture page, photo page, scan page, page size, margins, anchor, fit
related: /tools/pages.add-image, /tools/pages.insert, /tools/convert.images-to-pdf, /help/tools
---
«Bild als Seite einfügen» fügt Bilder als neue Seiten in das geöffnete Dokument ein, zum Beispiel ein Foto oder eine gescannte Seite. Die Grösse der Seiten und die Lage des Bilds darauf sind wählbar. Um aus Bildern ein neues Dokument zu machen, [Bilder zu PDF](/help/tool-convert-images-to-pdf) verwenden; um ein Bild auf eine bestehende Seite zu setzen, [Inhalt bearbeiten](/help/tool-edit-content).

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, das die Seiten erhalten soll, in der Symbolleiste auf **Werkzeuge** klicken und **Bild als Seite einfügen** wählen. Oder **Ctrl+K** drücken, *bild hinzufügen* tippen und das Dokument auf der Seite des Werkzeugs wählen.
2. Auf **Bilder auswählen** klicken und eine oder mehrere Dateien wählen (Ctrl+Alt+I). Die Bilder lassen sich auch auf das Werkzeug ziehen, und ein kopiertes Bild lässt sich mit **Ctrl+V** einfügen. **Bilder hinzufügen** in der Symbolleiste nimmt später weitere auf.
3. In der Mitte die neuen Seiten prüfen. Liegt ein Bild auf der Seite, darauf klicken und dann **Nach links drehen** oder **Nach rechts drehen** wählen (die runden Pfeile in der Symbolleiste).
4. Die Stelle wählen. Die Seiten des Dokuments sind links unter **Einfügeposition**; die blaue Linie zeigt, wo die neuen Seiten hinkommen. Das Werkzeug beginnt hinter der zuletzt angezeigten Seite. Zwischen zwei andere Seiten klicken, um die Linie zu verschieben (danach verschieben die Pfeiltasten sie um eine Seite oder eine Reihe, **Bild auf** und **Bild ab** um einen Bildschirm, **Home** und **End** an den Anfang und ans Ende), oder in der Symbolleiste unter **Position** den Eintrag **Am Anfang** oder **Am Ende** wählen.
5. Passt die Grösse der Seiten nicht, in der Symbolleiste **Seite** ändern; **Seitenlayout** rechts legt die Ränder und den Platz des Bilds fest, siehe [Die Einstellungen](#the-settings).
6. Rechts die **Zusammenfassung** prüfen und auf **… Seiten hinzufügen** klicken (oder **Ctrl+Enter** drücken). Bis hierhin ist das Dokument unverändert.
7. Wählen, was mit dem Ergebnis geschieht: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Nach **In diesem Tab behalten** das Dokument mit **Ctrl+S** speichern.

### Die Einstellungen {#the-settings}

| Einstellung | Was sie macht | Standard |
| --- | --- | --- |
| **Seite** | **Wie Seite …**: die Grösse der Seite neben der Einfügestelle. **An Bild anpassen**: die Grösse des Bilds nach seiner Auflösung, plus die Ränder. **A4**, **A3**, **Letter** oder **Benutzerdefiniert** mit eigener **Breite** und **Höhe** | Wie die Seite neben der Einfügestelle |
| **Ränder** | Der leere Platz um das Bild | 10 mm |
| **Bild** | Wie das Bild die Seite füllt, siehe unten | Einpassen, proportional |
| **Anker** | Wo das Bild liegt, wenn es die Seite nicht füllt: einer von neun Plätzen | Mitte mittig |

Die Seite richtet sich immer nach dem Bild: Ein breites Foto erhält eine Seite im Querformat.

| **Bild** | Was dabei entsteht |
| --- | --- |
| **Einpassen, proportional** | Das ganze Bild, so gross wie möglich |
| **Füllen, proportional** | Kein leerer Platz innerhalb der Ränder; was übersteht, wird abgeschnitten |
| **Strecken** | Kein leerer Platz und nichts abgeschnitten, aber das Bild kann verzerrt sein |
| **Originalgrösse** | Die Grösse nach der Auflösung des Bilds; ein grösseres wird an den Rändern abgeschnitten |

> [!TIP] Ein Bild über die ganze Seite
> **Ränder** auf 0 mm setzen und **Seite: An Bild anpassen** wählen: Die Seite ist genau so gross wie das Bild.

### Die Liste der Bilder {#the-list-of-the-images}

**Bilder** links zeigt jedes Bild mit seiner Grösse und der Nummer seiner neuen Seite. Ein Bild ziehen, um die Reihenfolge zu ändern, oder **Alt+Auf** und **Alt+Ab** drücken. **Delete**, **Backspace** oder der Papierkorb in der Symbolleiste nimmt das ausgewählte Bild heraus. Jede Seite einer TIFF-Datei wird zu einer Seite.

Über der Vorschau zeigt **Ganz** jede neue Seite ganz und **100 %** in ihrer wirklichen Grösse.

### Was mit dem Dokument geschieht {#what-happens-to-the-document}

- Die Bilddateien werden nicht geändert. Ein JPEG-Foto kommt ohne Qualitätsverlust ins Dokument. Seine versteckten Daten – Ort und Zeit der Aufnahme, das Telefon – werden weggelassen.
- Das Dokument behält seine Lesezeichen, Links, Formularfelder und sein Passwort.
- Ein signiertes Dokument bleibt signiert: Die neuen Seiten werden hinter dem signierten Teil der Datei angefügt. Ein zertifiziertes Dokument lässt sich nur als Kopie ohne seine Signaturen speichern, siehe [Wenn nur eine Kopie gespeichert werden kann](/help/tools#when-only-a-copy-can-be-saved).
- Ein als PDF/A deklariertes Dokument bleibt so deklariert; das Ergebnis meldet, dass die neuen Seiten nicht geprüft wurden.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| **Seiten hinzufügen** ist grau | Es ist noch kein Bild da, oder eines ist nicht lesbar. Unter **Bilder** beim roten Bild auf **Datei entfernen** klicken |
| *«Bild als Seite einfügen» nimmt Bilder* | Eine PDF-Datei lässt sich hier nicht hinzufügen. Dafür [Seiten einfügen](/help/tool-pages-insert) verwenden |
| *Kein Bild in der Zwischenablage* | Zuerst ein Bild kopieren, nicht eine Datei oder einen Text |
| *Die Ränder lassen keinen Platz für das Bild.* | Unter **Ränder** einen kleineren Wert eintippen; der Text nennt den grössten möglichen |
| *Die … hinzugefügten Bilder verwerfen?* beim Verlassen des Werkzeugs | Die hinzugefügten Bilder gingen verloren. **Weiter hinzufügen** führt zurück zum Werkzeug |
| **Besitzerpasswort für …** | Der Autor des Dokuments erlaubt das Einfügen von Seiten nicht. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
