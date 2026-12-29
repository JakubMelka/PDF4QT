---
title: Text erkennen (OCR)
category: tools
order: 57
summary: Gescannte Seiten mit einer unsichtbaren Textebene durchsuchbar machen.
keywords: ocr, text erkennen, texterkennung, durchsuchbares pdf, gescannt, durchsuchbar machen, bild zu text, tesseract, text aus bild lesen, auswählbarer text, textebene, digitalisieren, prüfen, ocr-projekt, scan, scan durchsuchen, text aus scan kopieren, fotografierte seite, bild von text, textebene entfernen, erkannten text korrigieren, recognize text, text recognition, searchable pdf, scanned, make searchable, image to text, read text from image, selectable text, text layer, digitize, review, hocr, alto, tsv, ocr project, search a scan, copy text from a scan, photographed page, picture of text, remove text layer, correct recognized text
related: /tools/convert.ocr, /help/tool-convert-ocr-batch, /help/tool-pages-prepare-scans, /help/ocr-languages, /help/tools
---
«Text erkennen» liest den Text gescannter Seiten und legt ihn als unsichtbare Ebene über das Bild der Seite. Die Seite sieht gleich aus, der Text lässt sich danach aber suchen, auswählen und kopieren. Das hilft, wenn die Suche (Ctrl+F) in einem Scan nichts findet und sich kein Text auswählen lässt. Alles läuft auf diesem Computer: Weder die Seiten noch der erkannte Text werden irgendwohin gesendet.

### Schritt für Schritt {#step-by-step}

1. Das gescannte Dokument öffnen (von Papier geht es mit [Scannen zu PDF](/help/tool-convert-scan)), in der Symbolleiste auf «Werkzeuge» klicken und «Text erkennen (OCR)» wählen. Oder Ctrl+K drücken, *ocr* tippen und auf der Seite des Werkzeugs das Dokument wählen. Links steht die Liste der Seiten, in der Mitte die Seite, rechts die Einstellungen.
2. In der Symbolleiste auf die Sprachen klicken (der Knopf zeigt zum Beispiel *Englisch*) und die Sprachen des Textes anhaken. Das ist die wichtigste Einstellung: Mit einer falschen Sprache hat das Ergebnis viele Fehler.
3. Im linken Bereich die Seiten anhaken. Zu Beginn sind alle Seiten angehakt. Seiten, die bereits Text haben, werden von selbst übersprungen; die Zeile unter dem Namen der Seite sagt, warum.
4. Auf **N Seiten erkennen** klicken, den blauen Knopf in der Symbolleiste (N ist die Anzahl der Seiten). Der rechte Bereich zeigt den Fortschritt und die restliche Zeit. Das Dokument ist noch nicht geändert. **Stopp** beendet den Lauf; die bis dahin fertigen Seiten behalten ihre Ergebnisse.
5. Eine Karte oben im rechten Bereich sagt, wie viele Seiten und Wörter erkannt wurden. Dort auf **N Wörter prüfen** klicken oder den Tab **Prüfen** öffnen und die Wörter durchsehen, bei denen die Erkennung nicht sicher war. Dieser Schritt darf wegfallen: Er verbessert nur den Text.
6. Auf **Auf PDF anwenden** klicken, jetzt der blaue Knopf in der Symbolleiste. Wählen, was mit dem Ergebnis geschieht: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Wer es in diesem Tab behält, speichert das Dokument mit Ctrl+S; «Rückgängig» im Dokument entfernt die Textebene in einem Schritt.
7. Ausprobieren: Im Dokument Ctrl+F drücken und ein Wort suchen, das auf einer Seite zu sehen ist.

Haben einige angehakte Seiten noch kein Ergebnis, liest **Restliche N Seiten erkennen** im rechten Bereich nur diese. **Erneut erkennen (N Seiten)** im Tab **Einstellungen** wiederholt Seiten, die schon eines haben, zum Beispiel nach geänderten Einstellungen.

### Häufige Aufgaben {#frequent-tasks}

| Ziel | Vorgehen |
| --- | --- |
| Nur den Text holen, das PDF bleibt, wie es ist | Die Seiten erkennen und im Menü **Exportieren** *Reiner Text (TXT)…* wählen. Danach auf **Abbrechen** klicken und auf die Rückfrage des Werkzeugs **Verwerfen** wählen |
| Nur einen Teil einer Seite lesen | **Bereich hinzufügen** im Menü **Bereiche** wählen, dann ein Rechteck um den Teil ziehen |
| Eine Seite lesen, die auf der Seite liegt | **Ausrichtung automatisch erkennen** in den **Einstellungen**, Abschnitt **Bild**, einschalten oder die Drehung in den **Seiteneinstellungen…** der Seite festlegen. Um die Seite selbst zu drehen, [Seiten drehen](/help/tool-pages-rotate) verwenden |
| Eine Seite mit vielen Fehlern verbessern | Nur diese Seite anhaken, die Auflösung, das Layout oder die Modelle ändern und auf **Erneut erkennen (N Seiten)** klicken |
| Ein Wort oder eine Zeile neu erkennen | Das Wort im Tab **Prüfen** auswählen und im Menü **Mehr** **Neu erkennen…** wählen |
| An einem anderen Tag weitermachen | **Projekt speichern…** im Menü **Projekt** |
| Eine schlechte Textebene ersetzen | Von PDF4QT: **Textebene von PDF4QT ersetzen**, siehe unten. Die Ebene eines anderen Programms lässt sich nicht ersetzen |
| Viele Dateien erkennen | [Text stapelweise erkennen](/help/tool-convert-ocr-batch) |

### Seiten und Sprachen wählen {#choose-the-pages-and-languages}

- Der linke Bereich bietet alle Seiten, die aktuelle Seite, die in den Miniaturen ausgewählten Seiten oder einen Bereich wie `1-3, 8` an. Die Auswahl lässt sich auf gerade oder ungerade Seiten, Hochformat oder Querformat eingrenzen. Jede Seite hat auch ein Kästchen; ein Haken von Hand macht aus der Auswahl einen Bereich. Ein Klick auf eine Seite zeigt sie in der Mitte.
- **Seiten anhaken** hakt Seiten nach ihrer Art an: die sichtbaren Seiten, Seiten ohne Text, Seiten mit einer Textebene von PDF4QT, Seiten mit Fehlern oder Seiten mit zu prüfenden Wörtern.
- Die Schaltflächen **Wird übersprungen**, **Achtung** und **Zu prüfen** zeigen in der Liste nur solche Seiten. Nach einem Lauf enthält **Achtung** die Seiten, die fehlgeschlagen sind, übersprungen wurden, keinen Text haben oder sich seither geändert haben.
- Ein Rechtsklick auf eine Seite setzt oder entfernt ihren Haken, hakt nur diese Seite an, erkennt sie neu oder öffnet die **Seiteneinstellungen…**.
- Der Knopf der Sprachen in der Symbolleiste listet die installierten Sprachen auf; in sein Feld tippen, um eine zu finden. Jede Sprache des Textes anhaken, aber keine anderen: Jede macht die Erkennung langsamer. Die wichtigste Sprache steht zuerst; Alt+Auf und Alt+Ab ändern die Reihenfolge. Höchstens 32 Sprachen lassen sich anhaken. **OCR-Sprachen verwalten…** am Ende der Liste lädt weitere herunter.
- **Modelle** in den **Einstellungen**, Abschnitt **Erkennung**, wählt zwischen Schnell, Standard und Qualität. Schnell genügt für die meisten Scans. Eine Sprache ohne Modell der gewählten Art wird nie durch eine andere Art ersetzt: Das Werkzeug sagt, was fehlt. Siehe [Sprachen der Texterkennung](/help/ocr-languages).

### Seiten, die bereits Text haben {#pages-that-already-have-text}

Eine Seite aus einem Programm (nicht gescannt) hat ihren Text schon und braucht keine Erkennung; das Werkzeug überspringt sie. Was mit solchen Seiten geschieht, steht in den **Einstellungen**, Abschnitt **Erkennung**. **Seiten, die bereits Text haben** entscheidet über Seiten mit digitalem Text oder mit einer Textebene:

| Auswahl | Wirkung |
| --- | --- |
| Überspringen | Die Seiten werden ausgelassen (Standard) |
| Nur die gezeichneten Bereiche erkennen | Nur die selbst gezeichneten Bereiche werden gelesen; ein Bereich über vorhandenem Text ist nur für den Export |
| Textebene von PDF4QT ersetzen | Früher von PDF4QT geschriebene Ebenen werden neu erkannt; anderer Text wird übersprungen |
| Nur für den Export erkennen | Der Text lässt sich prüfen und exportieren, ins PDF wird nichts geschrieben |

**Seiten mit Text und gescannten Bildern** entscheidet über Seiten, die beides haben: **Überspringen** (Standard), **Bilder erkennen, Text dabei ausblenden**, das den vorhandenen Text behält und nur die Bilder liest, oder **Nur für den Export erkennen**.

### Einstellungen der Erkennung {#settings-of-the-recognition}

Für den ersten Lauf können diese Einstellungen bleiben, wie sie sind. Zu finden sind sie im Tab **Einstellungen**, Abschnitte **Erkennung** und **Bild**.

- **Seitenlayout** sagt, wie der Text auf der Seite liegt. «Automatisch» findet Spalten und Blöcke selbst; die anderen Möglichkeiten sind eine einzelne Spalte, ein einzelner Block, eine einzelne Zeile und verstreuter Text (ein Formular oder ein Plakat). **Alle Layouts anzeigen** bietet alle 12 an.
- **Erweitert** enthält den Schwellenwert für die Prüfung (ab Werk 80 von 100): Wörter mit einem tieferen Wert erscheinen unter **Prüfen**. Dazu kommen die Anzahl paralleler Prozesse und der Speicher für Bilder (mehr davon ist schneller, aber für andere Programme bleibt weniger übrig), ein Zeitlimit pro Seite (zu Beginn keines), erlaubte und verbotene Zeichen (zum Beispiel nur Ziffern) sowie eigene Wörter und Muster, je eines pro Zeile.
- Der Abschnitt **Bild** bereitet das Bild für die Erkennung vor. **Auflösung** ist ab Werk 300 DPI; 400 oder 600 DPI helfen bei kleiner Schrift, ein eigener Wert kann 150 bis 1200 DPI sein. **Schiefe Seiten gerade richten**, **Rauschen entfernen (leicht)** und **Hellen Text auf dunklem Grund umkehren** helfen bei schlechten Scans; zu Beginn sind sie ausgeschaltet. **Auflösung grosser Seiten reduzieren** (zu Beginn eingeschaltet) liest eine Seite, die für den Speicher zu gross ist, mit tieferer Auflösung; ausgeschaltet wird eine solche Seite übersprungen. Diese Einstellungen ändern nur das Arbeitsbild, nie das PDF; Kommentare und Formularfelder gehören nicht dazu.
- Um zu sehen, was die Erkennung sieht, im Menü **Ansicht** **Arbeitsbild** oder **Nebeneinander** wählen.
- Die Liste **Profil** im Abschnitt **Erkennung** speichert die aktuellen Einstellungen mit **Aktuelle speichern als…** unter einem Namen und lädt sie wieder.

### Bereiche und Einstellungen einer Seite {#regions-and-settings-of-one-page}

Meistens braucht es keine Bereiche: Das Layout «Automatisch» findet den Text selbst. Bereiche zeichnen lohnt sich, wenn Teile einer Seite die Erkennung stören oder wenn nur ein Teil gefragt ist.

- **Bereiche** in der Symbolleiste enthält **Bereich hinzufügen** (diese Fläche mit eigener Art, Reihenfolge, eigenen Sprachen und eigenem Layout lesen), **Ausgeschlossenen Bereich hinzufügen** (diese Fläche auslassen) und nach der Erkennung **Bereiche aus Blöcken**. Eine Seite mit einem zu erkennenden Bereich wird nur innerhalb ihrer Bereiche gelesen.
- Einen Bereich anklicken, um ihn auszuwählen, ziehen, um ihn zu verschieben, an einer Ecke ziehen, um die Grösse zu ändern. **Bereichseigenschaften…** ändert seine Einstellungen, Delete entfernt ihn.
- Zwei überlappende Bereiche mit verschiedenen Einstellungen verhindern den Start: Das Werkzeug nennt die Seite und beide Bereiche.
- **Seiteneinstellungen…** im Kontextmenü einer Seite gibt dieser Seite eigene Sprachen, ein eigenes Layout und eine eigene Drehung. **Gemeinsame Einstellungen verwenden** entfernt sie.
- Bei einer fotografierten Seite **Perspektive dieser Seite korrigieren** im Abschnitt **Bild** einschalten und die vier Ecken des Dokuments auf der Seite ziehen. Enter bestätigt sie, Esc bricht ab; mit **Ecken setzen** lassen sie sich später ändern. **Auf angehakte Seiten anwenden** verwendet dieselben Ecken für die angehakten Seiten gleicher Grösse. Nur das Arbeitsbild wird korrigiert; die Seite im PDF bleibt, wie sie ist.

### Wörter prüfen {#review-the-words}

1. Den Tab **Prüfen** öffnen. Er listet die Wörter jeder erkannten Seite auf. **Einblenden** auf *Zu prüfende Wörter* lassen oder alle Wörter, Wörter unter dem Schwellenwert, Wörter, die nicht im Wörterbuch stehen, korrigierte Wörter und andere wählen.
2. Auf das erste Wort klicken. Der Bereich zeigt das Bild des Wortes in seiner Zeile und darunter das Feld **Text** mit dem erkannten Text. Das Wort ist auch auf der Seite markiert.
3. Beides vergleichen. Stimmt der Text, Enter drücken. Sonst korrigieren und Enter drücken. Das nächste zu prüfende Wort folgt von selbst.
4. Bis zum letzten Wort weitermachen oder jederzeit aufhören und auf **Auf PDF anwenden** klicken: Die nicht geprüften Wörter werden so geschrieben, wie sie erkannt wurden.

Auch ein Klick auf ein Wort auf der Seite geht: Ein kleines Feld öffnet sich für eine schnelle Korrektur. Das Menü **Ansicht** schaltet die Markierungen der Wörter ein und aus und enthält eine Legende ihrer Farben.

- **Bestätigen und weiter** speichert den Text des Wortes und geht zum nächsten zu prüfenden Wort. **Überspringen** geht ohne Entscheid weiter, **Kein Text** kennzeichnet einen Fleck oder Strich, den die Erkennung für ein Wort gehalten hat.
- Das Feld **Zeile** ändert den Text der ganzen Zeile. **Vorherige** kehrt zum Wort davor zurück, **Original wiederherstellen** holt den erkannten Text zurück.
- **Mehr** (Alt+M) verbindet und trennt Wörter und Zeilen, verschiebt Zeilen, fügt ein fehlendes Wort (**Wort einfügen nach…**) oder eine fehlende Zeile (**Textzeile hinzufügen…**) ein, ändert den Rahmen eines Wortes (**Rahmen bearbeiten**), bestätigt alle Wörter einer Seite (**Alle auf der Seite bestätigen…**) und erkennt ein Wort oder eine Zeile neu (**Neu erkennen…**).
- Die Zuverlässigkeit ist ein Wert der Erkennung, keine Wahrscheinlichkeit. Ein hoher Wert beweist nicht, dass nichts fehlt. Die Seiten auf Zeilen durchsehen, die nicht gefunden wurden.
- «Rückgängig» und «Wiederholen» gelten für die Korrekturen, höchstens 200 Schritte zurück.
- Wird eine Seite mit eigenen Korrekturen neu erkannt, fragt das Werkzeug nach: **Korrekturen behalten (Seiten überspringen)** lässt solche Seiten in Ruhe, **Erkennen und vergleichen** zeigt beide Texte und lässt Seite für Seite wählen.

> [!IMPORTANT] Den Text zu korrigieren schwärzt das Bild nicht
> Ein korrigiertes oder gelöschtes Wort ist im Bild der Seite weiterhin sichtbar. Um heikle Inhalte zu entfernen, [Inhalt schwärzen](/help/tool-protect-redact) verwenden.

### Suchen und ersetzen {#find-and-replace}

Der Tab **Suchen** sucht einen Text in den erkannten Wörtern der aktuellen Seite, der angehakten Seiten oder aller Ergebnisse. **Weitersuchen** geht zum nächsten Treffer, ebenso Enter im Feld. **Alle ersetzen…** listet zuerst die Treffer auf und ersetzt sie dann in einem Schritt, der sich rückgängig machen lässt. Bei einem langen Dokument ist der Fortschritt zu sehen; **Stopp** lässt dann jedes Wort, wie es war. Nur der unsichtbare Text ändert sich, nie das Bild. Ein Ersatztext mit Leerzeichen wird abgelehnt, wenn der gesuchte Text keines hat, denn aus einem Wort würden zwei.

### Textebene schreiben {#write-the-text-layer}

**Auf PDF anwenden** schreibt die Ergebnisse der angehakten Seiten. Hat keine angehakte Seite ein Ergebnis, werden alle Seiten geschrieben, die eines haben. Der Abschnitt **Ausgabe** der Einstellungen bestimmt, wie:

- **Nur geprüfte Wörter schreiben** lässt die Wörter weg, die weder bestätigt noch korrigiert sind.
- **Prüfdaten im Dokument behalten** speichert die Zuverlässigkeit und die Korrekturen im PDF. So kann die Prüfung weitergehen, wenn die Datei wieder geöffnet wird. Die Datei wird grösser.
- **Gescannte Bilder komprimieren** ist zu Beginn ausgeschaltet. Einschalten macht die Datei kleiner: «Verlustfrei» ändert nie, wie die Seite aussieht. **Schwarzweisse Textscans** und **Benutzerdefiniert** können die Bilder verändern und müssen deshalb in der **Vorschau…** bestätigt werden, bevor die Ebene geschrieben wird.

**Textebene von PDF4QT entfernen…** im Menü **Projekt** entfernt die Ebene wieder von den angehakten Seiten. Der Text anderer Programme bleibt.

### Exportieren {#export}

Das Menü **Exportieren** speichert den erkannten Text als Datei, ohne das PDF zu ändern:

| Format | Datei |
| --- | --- |
| Reiner Text (TXT) | Der Text in Lesereihenfolge, UTF-8 |
| hOCR (HTML) | Wörter mit Rahmen und Zuverlässigkeit |
| ALTO XML 4 | Layout und Text für digitale Bibliotheken |
| TSV | Eine Tabelle der Wörter, kompatibel mit Tesseract |

Das Format wählen, und der Dialog **Erkannten Text exportieren** öffnet sich. Unter **Seiten** die angehakten Seiten, die aktuelle Seite oder alle Ergebnisse wählen, dann die Optionen des Formats, den Dateinamen und den Ordner festlegen und auf den Knopf unten klicken. **Eine Datei pro Seite** schreibt die Seiten einzeln. Bei reinem Text behält **Zeilen beibehalten** die Zeilen der Seite, und **Seitentrenner** sagt, was zwischen den Seiten steht. Am Schluss zeigen **Datei öffnen** und **Im Ordner anzeigen** das Ergebnis.

Der Export braucht die Berechtigung, den Inhalt des Dokuments zu kopieren.

### OCR-Projekte {#ocr-projects}

Ergebnisse, die nicht geschrieben oder gespeichert sind, gehen beim Schliessen des Werkzeugs verloren; vorher fragt es nach. **Projekt speichern…** im Menü **Projekt** bewahrt die Einstellungen, die Ergebnisse und die Korrekturen in einer Datei `.ocrproj` auf; **Projekt öffnen…** lädt sie wieder, die Arbeit kann also an einem anderen Tag weitergehen. Das Projekt enthält das PDF nicht: Das Projekt wie ein Dokument (Ctrl+O) oder aus dem Dateimanager öffnen, und PDF4QT öffnet das danebenliegende PDF mit «Text erkennen» oder fragt, wo das PDF ist. Wie der Export braucht das Speichern die Berechtigung, den Inhalt des Dokuments zu kopieren. Haben sich Seiten des Dokuments seither geändert, fragt das Werkzeug, ob nur die passenden Seiten geladen werden sollen oder alle zum Prüfen und Exportieren.

> [!WARNING] Ein Projekt ist lesbar
> Das Projekt und die exportierten Dateien enthalten den erkannten Text unverschlüsselt, auch wenn das Dokument verschlüsselt ist. Nur dort speichern, wo der Text gelesen werden darf.

### Tastatur {#keyboard}

| Tasten | Wirkung |
| --- | --- |
| + und −, 0 oder P | Vergrössern und verkleinern, Seite einpassen |
| Leertaste in der Liste der Seiten | Setzt oder entfernt die Haken der ausgewählten Seiten; Ctrl+A wählt alle aus |
| Ctrl+F | Der Tab «Suchen» |
| Enter oder F2 auf der Seite | Das Feld des aktuellen Wortes; Esc schliesst es |
| Enter | Bestätigen und weiter |
| Shift+Enter | Vorherige |
| Ctrl+Rechts | Überspringen |
| Ctrl+Delete | Kein Text |
| F2 beim Prüfen | Das Feld «Text» |
| Alt+M | Mehr |
| R, Shift+R | Der nächste und der vorherige Bereich der Seite |
| Delete | Entfernt den ausgewählten Bereich |

Ein Bereich lässt sich ohne Maus zeichnen. **Bereich hinzufügen** oder **Ausgeschlossenen Bereich hinzufügen** wählen und eine Pfeiltaste drücken: In der Mitte des sichtbaren Teils der Seite erscheint ein Fadenkreuz. Die Pfeiltasten verschieben es um 1 Pixel der Ansicht, mit Shift um 10 und mit Ctrl um 100. Enter oder die Leertaste setzt die erste Ecke und dann die gegenüberliegende, damit ist der Bereich hinzugefügt. Backspace geht einen Schritt zurück, Esc beendet das Zeichnen ohne Bereich.

Bei **Rahmen bearbeiten** verschieben die Pfeiltasten den Rahmen des Wortes um 1 Pixel der Ansicht, mit Shift um 10; mit Ctrl ändern sie die Grösse, mit Ctrl und Shift um 10 Pixel. Enter beendet die Änderung. Beim Setzen der Ecken einer fotografierten Seite geht Tab zur nächsten Ecke und Shift+Tab zur vorherigen, die Pfeiltasten verschieben sie, mit Shift um 10 Pixel.

### Signierte und geschützte Dokumente {#signed-and-protected-documents}

- Ein signiertes Dokument bleibt signiert: Die Ebene kommt hinter den signierten Teil der Datei, und die Signatur zeigt dann, dass das Dokument nach dem Signieren geändert wurde. Manche Arten von Signaturen können ungültig werden; eine Kopie lässt das Original unberührt.
- Ein Dokument, dessen Zertifizierung keine Änderungen erlaubt, ist nur für den Export. Jedes andere zertifizierte Dokument und ein Dokument, das sich als PDF/A oder PDF/UA ausweist, lässt sich nur als Kopie speichern, und diese ist ein gewöhnliches PDF.
- Ein Dokument, das keine Änderungen erlaubt, fragt nach seinem [Besitzerpasswort](/help/tools#the-document-does-not-allow-it), bevor die Ebene geschrieben wird. Ohne dieses lässt sich der Text trotzdem prüfen und, falls das Kopieren erlaubt ist, exportieren.
- In einem Dokument mit Tags wird die Ebene als Artefakt geschrieben; die Tags bleiben, wie sie sind.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Anzeige | Abhilfe |
| --- | --- |
| Auf dem Knopf steht *0 Seiten erkennen*, und er ist grau | Keine Seite ist angehakt, oder jede angehakte Seite wird übersprungen, weil sie bereits Text hat. Siehe die Schaltfläche **Wird übersprungen** und den Abschnitt *Seiten, die bereits Text haben* |
| *Keine Sprache angehakt* | In der Symbolleiste eine Sprache anhaken |
| *Modelle «…» sind nicht installiert* | Auf **OCR-Sprachen verwalten…** klicken und sie herunterladen oder unter **Modelle** Schnell wählen |
| Viele falsche Wörter | Zuerst die Sprachen kontrollieren. Dann 400 DPI, **Schiefe Seiten gerade richten** und die Modelle Qualität ausprobieren. Einen schlechten Scan am besten mit 300 DPI neu scannen |
| *Es wurde kein Text gefunden, obwohl die Seite nicht leer ist* | Eine andere Auflösung, eine andere Sprache oder ein anderes Layout ausprobieren oder **Leere Seiten erkennen** ausschalten |
| Der Text von Spalten oder einer Tabelle ist vermischt | Für jede Spalte einen Bereich zeichnen und die Reihenfolge festlegen oder ein anderes **Seitenlayout** wählen |
| *… überlappende Bereiche* | Einen der beiden Bereiche verschieben oder in der Grösse ändern oder beiden dieselben Einstellungen geben |
| *Übersprungen, zu gross* | Eine tiefere **Auflösung** wählen oder **Auflösung grosser Seiten reduzieren** einschalten |
| Einige Seiten sind fehlgeschlagen | Die Karte des Ergebnisses sagt, wie viele. Ihr Knopf hakt nur die fehlgeschlagenen Seiten an; die Einstellungen ändern und diese Seiten neu erkennen |
| *Die Textebene wurde nicht geschrieben* | Das Dokument wurde nicht geändert. Die Meldung nennt die Seite und den Grund; ihr Knopf entfernt den Haken dieser Seite und schreibt die anderen |
| *Verlustbehaftete Komprimierung ist nicht bestätigt* | Im Abschnitt **Ausgabe** auf **Vorschau…** klicken und die Bilder dort bestätigen oder «Verlustfrei» wählen |
| **Auf PDF anwenden** oder **Exportieren** bleibt grau | Zuerst die Seiten erkennen. Ein zertifiziertes Dokument ist unter Umständen nur für den Export; ein Dokument, das kein Kopieren erlaubt, lässt sich nicht exportieren |
| Die Erkennung dauert zu lange | Die Haken nicht benötigter Sprachen entfernen, die Modelle Schnell und 300 DPI verwenden |

### Was das Werkzeug nicht macht {#what-the-tool-does-not-do}

- Es macht aus einem Scan keinen bearbeitbaren Text: Das Bild bleibt, der Text liegt unsichtbar darüber.
- Es richtet die Seiten des PDF nicht gerade, teilt sie nicht und schneidet sie nicht zu. Das macht [Gescannte Seiten vorbereiten](/help/tool-pages-prepare-scans); am besten vor der Erkennung ausführen.
- Es fügt keine Tags hinzu, ein Scan wird also kein barrierefreies Dokument.
- Es liest Handschrift nicht zuverlässig.
- Für viele Dateien auf einmal [Text stapelweise erkennen](/help/tool-convert-ocr-batch) verwenden.

### Assistenten {#assistants}

KI-Assistenten können das Werkzeug über die Aktion `ocr` nutzen (siehe [Was Assistenten können](/help/ai-tools)). Ein Assistent kann die Textebene schreiben oder nur den erkannten Text von höchstens 50 Seiten pro Anfrage lesen. Beim Lauf eines Assistenten prüft niemand die Wörter, und ein fehlendes Sprachmodell wird dafür nie heruntergeladen. Solange dieses Werkzeug eigene, noch nicht geschriebene Ergebnisse enthält oder ein Formularfeld zum Bearbeiten offen ist, kann ein Assistent nicht ins Dokument schreiben. Ein gesperrtes Dokument, ein als Seiten angezeigtes XFA-Formular und ein Dokument mit gesperrten Anhängen geben einem Assistenten weder eine Ebene noch ihren Text.
