---
title: Sprachen der Texterkennung
category: tools
order: 59
summary: Sprachmodelle der Texterkennung herunterladen, importieren und entfernen.
keywords: ocr-sprachen, sprachmodelle, texterkennung, sprache herunterladen, sprache importieren, schnell, standard, qualität, beste, ocr-sprachen verwalten, tschechisch, deutsch, chinesisch, französisch, polnisch, sprache hinzufügen, sprache fehlt, nicht installiert, ocr languages, language models, tesseract, traineddata, tessdata, download language, import language, fast, quality, best, manage ocr languages, czech, german, chinese, french, polish, add language, language missing, not installed
related: /settings/general#text-recognition-models, /tools/convert.ocr, /tools/convert.ocr-batch, /help/settings-general
---
Die Texterkennung braucht für jede Sprache, die sie liest, ein Modell. Tschechisch, Englisch, Slowakisch, Deutsch, Spanisch, Russisch und Chinesisch (vereinfacht und traditionell) sind integriert und funktionieren ohne Internet. Alle anderen Sprachen werden auf Wunsch heruntergeladen; das Internet ist nur für den Download nötig.

Das Fenster **OCR-Sprachen verwalten** zeigt eine Tabelle aller Sprachen: Name und Code, Modellsatz, Grösse und Zustand. Es öffnet sich über die Sprachen von [Text erkennen](/tools/convert.ocr) und [Text stapelweise erkennen](/tools/convert.ocr-batch) sowie über [Einstellungen › Allgemein](/settings/general#text-recognition-models).

Um ein Dokument in einer nicht integrierten Sprache zu lesen: das Fenster öffnen, die Sprache herunterladen, das Fenster schliessen und dann die Sprache in der Sprachliste des Werkzeugs anhaken.

### Schnell, Standard und Qualität {#fast-standard-and-quality}

| Modelle | Was sie sind |
| --- | --- |
| Schnell | Die kleinsten und schnellsten; für die oben genannten Sprachen integriert |
| Standard | Grösser und langsamer; müssen heruntergeladen werden |
| Qualität | Die grössten und langsamsten; müssen heruntergeladen werden, nicht immer besser |

Mit «Schnell» beginnen. Welchen Satz ein Werkzeug verwendet, wird dort in der Liste *Modelle* gewählt. «Qualität» ausprobieren, wenn ein sauberer Scan immer noch mit vielen Fehlern gelesen wird. Jeder Satz hat eigene Modelle: Eine für «Qualität» heruntergeladene Sprache fehlt bei «Schnell». Eine Erkennung nimmt nie von sich aus Modelle aus einem anderen Satz.

### Herunterladen {#download}

1. Die Sprache über ihren Namen oder ihren Code suchen, zum Beispiel `ces`. Die Listen über der Tabelle grenzen auf einen Modellsatz oder einen Zustand ein. Auf eine Spalte klicken, um danach zu sortieren. Mit der Tastatur wählen Alt+Links und Alt+Rechts die Spalte, Alt+Auf und Alt+Ab die Reihenfolge.
2. Ein oder mehrere Modelle auswählen und auf **Herunterladen** klicken; mit Ctrl oder Shift lassen sich mehrere auswählen. Das Fenster zeigt die Gesamtgrösse und den Ordner und fragt vor dem Start nach.
3. Warten, bis der Zustand «Installiert» ist. Dann das Fenster mit **Schliessen** schliessen und die Sprache im Werkzeug anhaken. **Download abbrechen** stoppt den Download, **Wiederholen** versucht einen fehlgeschlagenen nochmals. **Aktualisieren** holt eine neuere Version eines installierten Modells.

Ein fehlgeschlagener Download beschädigt nie eine ältere Version, die funktioniert. Wird das Fenster während eines Downloads geschlossen, fragt es nach: **Downloads abbrechen und schliessen** oder **Weiter herunterladen**.

### Was gesendet wird {#what-is-sent}

Die Modelle kommen über https aus den offiziellen Tesseract-Ablagen `tessdata_fast`, `tessdata` und `tessdata_best` auf GitHub. Jede Datei wird vor der Verwendung anhand ihrer Grösse und ihres SHA-256 geprüft. PDF4QT lädt kein Modell von sich aus herunter, weder während einer Erkennung noch für einen Assistenten.

- Wie bei jedem Download sieht der Server (GitHub) die eigene IP-Adresse, die Zeit und das verlangte Modell.
- Die Anfrage weist sich als Modell-Download von PDF4QT aus.
- Sprache und Region des Systems werden nicht gesendet.
- Dokumente und erkannter Text werden nie gesendet.

### Importieren {#import}

**Aus Datei importieren…** fügt eine Tesseract-Modelldatei `.traineddata` von höchstens 256 MB hinzu, zum Beispiel eine, die für eine alte Schrift trainiert wurde. Dabei wird gewählt, in welchem Satz sie angeboten wird. PDF4QT kann die Herkunft einer solchen Datei nicht prüfen: nur Dateien aus einer vertrauenswürdigen Quelle importieren. Ein importiertes Modell ist eine eigene Sprache und ersetzt nie ein integriertes.

### Entfernen, Ausblenden / Einblenden {#remove-hide-show}

- **Benutzermodell entfernen** löscht heruntergeladene oder importierte Modelle. Hat die Sprache ein integriertes Modell, wird wieder dieses verwendet.
- Integrierte Modelle lassen sich nicht entfernen. **Ausblenden / Einblenden** nimmt eine Sprache aus den Listen der Werkzeuge oder holt sie zurück.
- Während einer Erkennung werden keine Modelle entfernt oder importiert.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| Die Sprache steht zweimal oder öfter in der Tabelle | Jede Zeile ist ein Modellsatz: Schnell, Standard und Qualität. Den Satz herunterladen, den das Werkzeug verwendet |
| Das Werkzeug meldet immer noch, dass die Modelle nicht installiert sind | Die Sprache ist für einen anderen Satz heruntergeladen. Diesen Satz in der Liste *Modelle* des Werkzeugs wählen oder den fehlenden herunterladen |
| Die Sprache fehlt in der Liste des Werkzeugs | Sie ist ausgeblendet. Hier auswählen und auf **Ausblenden / Einblenden** klicken |
| Zustand *Fehler* | Die Zeile auswählen: Der Text unter der Tabelle nennt den Grund. Internetverbindung und freien Platz auf der Festplatte prüfen und auf **Wiederholen** klicken |
| Zustand *Inkompatibel* | Das Modell wurde für eine andere Version der Texterkennung gemacht. Nochmals herunterladen |
| Ein Knopf ist grau | Den Mauszeiger darüber halten: Der Hinweis sagt, was zuerst auszuwählen ist. Während einer Erkennung lassen sich Modelle nicht ändern |

### Wo die Dateien liegen {#where-the-files-are}

Unten im Fenster steht der Ordner der eigenen Modelle, **Ordner öffnen** öffnet ihn. Das Kommandozeilen-Werkzeug PdfTool verwendet dieselben Modelle.
