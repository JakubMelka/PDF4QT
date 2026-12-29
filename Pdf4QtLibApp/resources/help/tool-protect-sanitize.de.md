---
title: Versteckte Daten entfernen
category: tools
order: 50
summary: Vor dem Weitergeben eines Dokuments die Daten entfernen, die beim Lesen nicht zu sehen sind.
keywords: versteckte daten, verborgene daten, metadaten, metadaten löschen, bereinigen, dokument säubern, datenschutz, privatsphäre, anonym, autor entfernen, mein name in der datei, dokumentinfos, kommentare, alle kommentare löschen, anhänge, lesezeichen, ocr-text, vor dem versenden, hidden data, metadata, delete metadata, sanitize, clean a document, privacy, anonymous, remove author, my name in the file, document info, comments, delete all comments, attachments, bookmarks, ocr text, before sending
related: /tools/protect.sanitize, /tools/protect.redact, /tools/protect.remove-links, /help/tools
---
Eine PDF-Datei verrät mehr als ihre Seiten: wer sie geschrieben hat, mit welchem Programm und wann, was beim Prüfen notiert wurde, welche Dateien angehängt sind. «Versteckte Daten entfernen» zeigt, was ein Dokument enthält, und entfernt, was angehakt ist. Am besten vor dem Versenden oder Veröffentlichen eines Dokuments verwenden.

Der Text und die Bilder der Seiten bleiben. Um etwas zu entfernen, das auf einer Seite zu sehen ist, [Inhalt schwärzen](/help/tool-protect-redact) verwenden.

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Versteckte Daten entfernen** wählen. Oder **Ctrl+K** drücken, *versteckte daten* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Das Werkzeug durchsucht das Dokument. **Gefundene Arten** links sagt, wie viele Arten versteckter Daten es hat. Eine Art mit dem Vermerk **Nicht gefunden** ist nicht vorhanden und lässt sich nicht anhaken.
3. In der Mitte anhaken, was entfernt werden soll. **Vorgabe** in der Symbolleiste hakt eine ganze Gruppe auf einmal an, siehe [Vorgaben](#presets).
4. Auf **Versteckte Daten entfernen** klicken (oder **Ctrl+Enter** drücken).
5. Der rechte Bereich zeigt, was entfernt wurde, und die Grösse der Datei vorher und nachher.
6. Wählen, was mit dem Ergebnis geschieht. Empfohlen ist **Als Kopie speichern**; der Name der Kopie endet mit *_clean*. Diese Kopie versenden, das Original enthält weiterhin alle Daten.

### Was sich entfernen lässt {#what-can-be-removed}

| Art | Was verschwindet |
| --- | --- |
| **Dokumentinfos** | Der Autor, der Titel, das Thema, die Stichwörter, das Programm, mit dem das Dokument erstellt wurde, und die Datumsangaben |
| **Alle Metadaten** | Alle XMP-Metadaten: eine Beschreibung des Dokuments, seiner Seiten, Bilder und Schriften, gedacht für Programme. Oft stehen darin der Autor und der Titel nochmals |
| **Kommentare und Markierungen** | Notizen, Hervorhebungen, Unterstreichungen, Textfelder, Stempel, Zeichnungen und andere Kommentare mit ihren Antworten. **Auch auf den Seiten sind sie dann weg**, also behalten, wenn jemand einen Teil des Inhalts als Textfeld geschrieben hat |
| **Dateianhänge** | Die Dateien, die am Dokument und an seinen Kommentaren hängen |
| **Gliederung** | Die Lesezeichen |
| **Seitenbezeichnungen** | Eine besondere Nummerierung der Seiten, zum Beispiel i–xii und dann 1–1580. Die Seiten werden danach ab 1 nummeriert |
| **Eingebetteter Suchindex** | Eine Wortliste, die manche Programme für eine schnellere Suche in der Datei speichern |
| **Seitenminiaturen** | Kleine Bilder der Seiten, die in der Datei gespeichert sind. Darauf kann ein älterer Stand einer Seite zu sehen sein |
| **Unsichtbarer Text (OCR-Ebene)** | Der erkannte Text hinter gescannten Seiten. Ohne ihn lassen sich diese Seiten nicht durchsuchen, ihr Text nicht kopieren und nicht vorlesen |
| **Signaturfelder** | Die Felder mit den digitalen Signaturen, den Namen, den Gründen und den Zertifikaten. Nur sichtbar, wenn das Dokument welche hat |

### Vorgaben {#presets}

Eine Vorgabe setzt nur die Haken in der Liste, entfernt wird noch nichts. Die Liste lässt sich danach ändern; auf dem Knopf steht dann **Vorgabe: Benutzerdefiniert**.

| Vorgabe | Was sie anhakt |
| --- | --- |
| **Standard** | Alles ausser dem unsichtbaren Text und den Signaturfeldern. Damit beginnt das Werkzeug beim ersten Mal, später mit der zuletzt verwendeten Auswahl |
| **Vor dem Versenden** | Dokumentinfos, Metadaten, Kommentare, Suchindex und Miniaturen. Anhänge, Lesezeichen und Seitenbezeichnungen bleiben |
| **Vor dem Veröffentlichen** | Dasselbe und die Anhänge |
| **Alles** | Jede Art, auch den unsichtbaren Text und die Signaturfelder |
| **Alle abwählen** | Nichts, von Hand wählen |

### Was das Werkzeug nicht entfernt {#what-the-tool-does-not-remove}

Das Werkzeug entfernt nur die Arten aus der Tabelle oben. Den Rest selbst kontrollieren:

- was in **Formularfeldern** ausgefüllt ist,
- **Links** – dafür [Externe Links entfernen](/help/tool-protect-remove-links) verwenden,
- ausgeblendete **Ebenen**, siehe den Bereich **Ebenen** des Dokuments,
- Skripte des Dokuments,
- Text, der nicht zu sehen ist, weil er weiss oder von einem Bild verdeckt ist – eine solche Stelle mit [Inhalt schwärzen](/help/tool-protect-redact) markieren,
- Inhalt ausserhalb des sichtbaren Teils einer Seite,
- den **Namen der Datei**.

Die Kopie von [Inhalt schwärzen](/help/tool-protect-redact) enthält nur die sichtbaren Seiten: keine Formularfelder, Links, Skripte und ausgeblendeten Ebenen, auch keinen Inhalt ausserhalb der Seiten. Ihr Text lässt sich dafür nicht mehr durchsuchen.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die ganze Datei wird neu geschrieben. Ältere Fassungen der Seiten, die eine PDF-Datei in sich aufbewahren kann, werden nicht mitkopiert. Was entfernt wurde, ist also wirklich weg.
- Ein signiertes Dokument lässt sich nur als Kopie speichern, und die Signaturen der Kopie sind nicht gültig. **Signaturfelder** anhaken, um sie ganz zu entfernen.
- Eine Kennzeichnung als PDF/A (Archive) oder PDF/UA (barrierefreie Dokumente) wird entfernt.
- Ein Passwort und die Einschränkungen des Dokuments bleiben.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Anzeige | Abhilfe |
| --- | --- |
| **Versteckte Daten entfernen** ist grau | Nichts ist angehakt, oder das Dokument enthält nichts Verborgenes (**Nichts Verborgenes gefunden**). Die Statusleiste sagt, was zutrifft |
| *Suchen und Kopieren funktionieren auf … Seiten nicht mehr* | Der unsichtbare Text gescannter Seiten ist angehakt. Den Haken entfernen, damit das Dokument durchsuchbar bleibt |
| *Die XMP-Metadaten des Dokuments sind nicht lesbar* | Zusätzlich **Alle Metadaten** anhaken; die Metadaten werden dann als Ganzes entfernt |
| *Die Berechtigungen des Dokuments erlauben keine Änderung der Kommentare und Formularfelder* | Die Haken der in der Meldung genannten Arten entfernen oder das Dokument mit seinem Besitzerpasswort entsperren |
| **Besitzerpasswort für …** | Der Autor erlaubt keine Änderungen. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
