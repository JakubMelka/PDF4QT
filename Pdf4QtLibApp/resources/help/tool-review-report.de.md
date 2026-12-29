---
title: Dokumentbericht
category: tools
order: 82
summary: Ein Bericht über Informationen, Skripte, Ziele und Struktur des Dokuments.
keywords: bericht, dokumentinfo, informationen über ein pdf, javascript, skripte, benannte ziele, strukturbaum, tags, xmp, metadaten, xml-export, struktur als xml, schriften, schriftarten, liste der schriften, farbräume, farben, icc-profil, srgb, cmyk, rgb, sonderfarben, druckfarben, bericht als pdf, bericht drucken, datei-hashes, prüfsumme, sha256, md5, seitenrahmen, seitengrösse, berechtigungen, report, document info, information about a pdf, scripts, named destinations, structure tree, metadata, xml export, structure as xml, fonts, list of fonts, color spaces, colors, icc profile, spot colors, inks, report as pdf, print a report, file hashes, checksum, page boxes, page size, permissions
related: /tools/review.report, /tools/review.object-inspector, /tools/review.statistics, /help/document-properties, /help/tools
---
Der Dokumentbericht schreibt alles, was PDF4QT über ein Dokument weiss, in eine Datei zum Aufbewahren, Senden oder Drucken: Eigenschaften, Schriften, Farben, Seitengrössen, Skripte, Prüfsummen und mehr. Am Dokument ändert sich nichts.

Nur schnell den Titel, die Schriften oder die Sicherheit ansehen? Die [Dokumenteigenschaften](/help/document-properties) (Ctrl+D) zeigen sie ohne Datei.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in seiner Symbolleiste auf **Werkzeuge** klicken und **Dokumentbericht** wählen. Oder **Ctrl+K** drücken, *bericht* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Links die gewünschten **Abschnitte** anhaken. In der Mitte steht eine Vorschau des Berichts; ein Klick auf den Namen eines Abschnitts scrollt dorthin.
3. In der Symbolleiste auf **HTML** klicken, um ein anderes Format zu wählen: **Text**, **HTML**, **XML** oder **PDF**. HTML eignet sich zum Lesen am Bildschirm, PDF zum Drucken und Senden.
4. Auf **Bericht erstellen** klicken. Dateinamen eingeben, mit **Durchsuchen…** den Ordner wählen und auf **Bericht speichern** klicken.
5. Der Bericht öffnet sich in dem Programm, das das System für solche Dateien verwendet, zum Beispiel in einem Webbrowser. Soll er das nicht, das Häkchen bei **Bericht nach dem Speichern öffnen** entfernen. Ein PDF öffnet sich in PDF4QT; dort heisst das Kontrollkästchen **Bericht in neuem Tab öffnen**.
6. **Schliessen** führt zurück zum Dokument.

### Abschnitte {#sections}

| Abschnitt | Was er enthält | Am Anfang |
| --- | --- | --- |
| **Grundlegende Informationen** | Titel, Autor, Daten, PDF-Version, Seiten und ihre Grösse, Dateigrösse, Formular, Verschlüsselung und Berechtigungen, die angegebenen Normen (zum Beispiel PDF/A) | Ein |
| **Datei-Hashes** | Die Prüfsummen MD5, SHA1, SHA256, SHA384 und SHA512 der gespeicherten Datei | Aus |
| **Metadaten (XMP)** | Die Informationen über das Dokument, die darin als XML gespeichert sind | Ein |
| **JavaScript** | Jedes Skript des Dokuments, als Text | Ein |
| **Benannte Ziele** | Die benannten Stellen, zu denen Links führen können. *Nicht aufgelöst* bedeutet, dass es die Seite nicht gibt | Ein |
| **Seitenrahmen** | Die Grössen der Seiten in Millimetern: das Papier (Media Box), die sichtbare Seite (Crop Box), der bedruckte Bereich mit dem Rand für den Beschnitt (Bleed Box), die Seite nach dem Schneiden (Trim Box) und ihr Hauptinhalt (Art Box) | Ein |
| **Strukturbaum** | Die Tags eines Dokuments mit Tags – seine Überschriften, Absätze und Tabellen, wie ein Bildschirmleser sie vorliest | Ein |
| **Farbräume** | Die Arten, wie das Dokument seine Farben beschreibt – zum Beispiel RGB, CMYK, ein ICC-Profil oder eine Sonderfarbe – mit Details, wovon sie verwendet werden und auf welchen Seiten | Aus |
| **Druckfarben** | Die Prozessfarben und die Sonderfarben (fertig gemischte Farben), mit denen das Dokument gedruckt wird. Jede beginnt mit einem Kreis in ihrer Farbe und dem Farbwert, zum Beispiel *#00FFFF* | Aus |
| **Schriftarten** | Die Schriften: der Typ, ob sie in der Datei eingebettet sind, die Ersatzschriften für fehlende und die Seiten. **Zeichentabellen der Schriften einschliessen** auf der rechten Seite ergänzt die Liste der Zeichen jeder Schrift | Aus |

Ein Abschnitt, für den das Dokument nichts enthält, ist grau und nennt den Grund, zum Beispiel *Das Dokument hat keine XMP-Metadaten.*

**Seiten** auf der linken Seite beschränkt **JavaScript**, **Benannte Ziele** und **Seitenrahmen** auf einige Seiten, siehe [Seiten wählen](/help/tools#choose-pages). Die anderen Abschnitte beschreiben immer das ganze Dokument.

### Farbräume {#color-spaces}

Derselbe Farbraum steht nur einmal in der Liste, auch wenn viele Seiten oder Bilder ihn verwenden.

| Spalte | Was sie sagt |
| --- | --- |
| **Typ** | Die Art des Farbraums. **DeviceRGB**, **DeviceCMYK** und **DeviceGray** sind Farben ohne Profil, **ICC-basiert** hat ein Profil, **Separation** und **DeviceN** sind Sonderfarben, **Indiziert** ist die Palette eines Bildes |
| **Komponenten** | Aus wie vielen Zahlen eine Farbe besteht, zum Beispiel 4 bei CMYK |
| **Details** | Der Name und die Version des ICC-Profils und ob es sRGB ist, die Anzahl Farben einer Palette, der Weisspunkt und die Farben, die beim Fehlen einer Sonderfarbe verwendet werden (**Alternativ**) |
| **Farbmittel** | Die Sonderfarben mit Kreisen in ihren Farben |
| **Verwendet von** | **Bilder**, **Seiteninhalt** (Text und Zeichnungen) und andere. **Nichts (nur in den Ressourcen)** bedeutet, dass keine Seite damit zeichnet |
| **Seiten** | Die Seiten mit dem Farbraum |

Die Kreise zeigen die Farben so, wie sie am Bildschirm aussehen. Die Druckfarbe auf dem Papier kann anders aussehen.

### Formate und Daten {#formats-and-dates}

| Format | Wofür |
| --- | --- |
| **Text** | Reiner Text mit ausgerichteten Tabellen, für eine E-Mail oder einen Texteditor. Die Farben stehen nur als Werte da |
| **HTML** | Zum Lesen und Drucken in einem Webbrowser |
| **XML** | Für andere Programme. Zahlen und Daten haben immer die Form, die Programme erwarten, egal welches Datumsformat gewählt ist. Die Farben stehen nur als Werte da |
| **PDF** | Zum Drucken, Senden und Aufbewahren: nummerierte Seiten mit den Abschnitten als Lesezeichen, der Text lässt sich durchsuchen und kopieren. Die Seiten haben das Format A4 oder Letter, wie im jeweiligen Land üblich |

Ein Bericht als PDF hat höchstens 5000 Seiten. Ist der Bericht länger, steht das auf der ersten und der letzten Seite; die anderen Formate enthalten alles.

**Kurze Datumsangaben** in der Symbolleiste legt fest, wie Daten geschrieben werden: **Kurz**, **Lang**, **ISO** oder **RFC 2822**. Das Menü zeigt das heutige Datum in jeder dieser Formen. In der gespeicherten Datei, ausser bei XML, stehen die Daten und Zahlen so wie in der Vorschau.

Die Vorschau kürzt einen Text, der für seine Spalte zu lang ist, mit **…** ab. Sonderfarben, die keinen Platz haben, werden nur gezählt, zum Beispiel **+1**. Mit der Maus auf die Zelle zeigen, um alles zu sehen; im gespeicherten Bericht steht immer alles.

### Häufige Aufgaben {#common-tasks}

- **Prüfen, ob eine Datei dem Original entspricht.** Nur **Datei-Hashes** anhaken, den Bericht erstellen und den SHA256 mit jenem vom Absender vergleichen. Ein einziges anderes Zeichen bedeutet eine andere Datei.
- **Herausfinden, warum der Text auf einem anderen Computer anders aussieht.** **Schriftarten** anhaken und nach Schriften suchen, die nicht eingebettet sind.
- **Sehen, was die Skripte eines Formulars tun.** **JavaScript** anhaken. Die Skripte werden nur als Text geschrieben und nie ausgeführt. Skripte eines XFA-Formulars (einer älteren Art von Formularen) können fehlen.
- **Vor dem Drucken die Seitengrössen prüfen.** **Seitenrahmen** anhaken.
- **Die Farben prüfen, bevor das Dokument an eine Druckerei geht.** **Farbräume** und **Druckfarben** anhaken. Eine Druckerei will oft nur CMYK und die vereinbarten Sonderfarben; nach **DeviceRGB** und nach unbekannten Sonderfarben suchen.
- **Den Bericht drucken.** **PDF** wählen, den Bericht erstellen und in seinem Tab Ctrl+P drücken.

### Die ganze Datei als XML {#the-whole-file-as-xml}

**Struktur als XML** schreibt jedes innere Objekt der Datei als XML. Das ist für Entwickler, die Dokumente mit anderen Werkzeugen untersuchen oder vergleichen wollen.

1. In der Symbolleiste auf **Bericht** klicken und **Struktur als XML** wählen. Die Vorschau zeigt die ersten Zeilen.
2. Rechts die **XML-Optionen** einstellen.
3. Auf **XML exportieren** klicken und die Datei speichern.

| Option | Was sie bewirkt |
| --- | --- |
| **Streams als Hexadezimaldaten exportieren** | Fügt die Daten der Streams (Bilder, Schriften, die Zeichnung der Seiten) unverändert hinzu. Die Datei ist dann um ein Mehrfaches grösser als das PDF |
| **Streams wenn möglich als Text exportieren** | Fügt die Daten decodiert hinzu, als Text, wo es Text ist. Nur eine dieser zwei Optionen kann eingeschaltet sein; ohne sie werden die Daten weggelassen |
| **XML einrücken** | Macht es besser lesbar; am Anfang eingeschaltet |
| **Zeichenketten nie in Text umwandeln** | Schreibt jeden Textwert als Zahlen, damit bei der Umwandlung nichts verloren geht |

Um einzelne Objekte am Bildschirm anzusehen, den [Objektinspektor](/help/tool-review-object-inspector) verwenden.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| **Bericht erstellen** ist grau | Mindestens einen Abschnitt anhaken und den Seitenbereich korrigieren. Nach dem Speichern eines Berichts wartet der Knopf auf eine Änderung: Ein Bericht mit denselben Einstellungen wäre derselbe |
| *Zuerst das Dokument speichern* bei **Datei-Hashes** | Das Dokument hat ungespeicherte Änderungen, die Datei entspricht also nicht dem, was zu sehen ist. Speichern (Ctrl+S) |
| *Der Bericht ist veraltet* | Das Dokument oder die Einstellungen haben sich geändert, seit der Bericht erstellt wurde. Nochmals erstellen |
| **Bericht erstellen** fragt nach dem Besitzerpasswort | **JavaScript**, **Metadaten (XMP)** und die Daten der Streams sind Inhalt des Dokuments, und dieses Dokument erlaubt das Kopieren nicht. Das Besitzerpasswort eingeben oder das Häkchen bei diesen Abschnitten entfernen. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
| *Nicht alle Skripte konnten gelesen werden*, *Nicht alle Schriften konnten gelesen werden* im Bericht | Das Dokument hat zu viele davon; die übrigen stehen im Bericht |
| Die Liste endet mit *nur die ersten … sind aufgeführt* | Ein Abschnitt enthält höchstens 100 000 benannte Ziele oder Strukturelemente |

Auch für ein gesperrtes Dokument lässt sich ein Bericht erstellen.

### Kommandozeile {#command-line}

`pdftool` schreibt dieselben Abschnitte: `info`, `info-metadata`, `info-javascript`, `info-dests`, `info-page-boxes`, `info-struct-tree`, `info-inks`, `info-fonts` und `xml`. Farbräume und PDF gibt es dort nicht.

### Assistenten {#assistants}

Ein KI-Assistent kann die Abschnitte lesen und den Bericht speichern, siehe [Was Assistenten können](/help/ai-tools).
