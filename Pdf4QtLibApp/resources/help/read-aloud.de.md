---
title: Vorlesen
category: open-and-view
order: 48
summary: Den Text eines Dokuments mit einer Stimme des Systems vorlesen lassen, und die Einstellungen der Stimme.
keywords: sprache, vorlesen, text vorlesen, sprachausgabe, tts, sprechen, stimme, sprachsynthese, gebietsschema, tempo, schneller, langsamer, geschwindigkeit, tonhöhe, lautstärke, hörprobe abspielen, barrierefreiheit, zuhören, kein ton, speech, read aloud, text to speech, tts, speak, voice, voice synthesizer, speech engine, language, locale, rate, faster, slower, speed, pitch, volume, play sample, accessibility, listen, no sound
related: /settings/speech, /help/read-documents, /help/tool-convert-audiobook, /help/keyboard-shortcuts
---
PDF4QT kann den Text eines Dokuments mit einer Stimme des Betriebssystems vorlesen. Um das Gesprochene als Tondatei zu speichern, gibt es das Werkzeug [Hörbuch erstellen](/help/tool-convert-audiobook).

## Ein Dokument vorlesen lassen {#read-a-document}

1. Das Dokument öffnen. Oben in der Seitenleiste auf das Symbol mit dem Lautsprecher (**Sprache**) klicken; **F4** blendet die Seitenleiste ein, wenn sie ausgeblendet ist.
2. Zur Seite gehen, auf der das Vorlesen beginnen soll, zum Beispiel ihre Nummer ins Seitenfeld der Symbolleiste eintippen.
3. Die **Sprache** des Textes und eine passende **Stimme** wählen.
4. Auf **Wiedergeben** klicken. Beim ersten Mal liest PDF4QT den Text des ganzen Dokuments ein, das dauert bei einem grossen Dokument einen Moment. Danach liest es ab dem Anfang der sichtbaren Seite vor, Block für Block und Seite für Seite, bis zum Ende des Dokuments.
5. Der Knopf daneben (**Pause**) hält das Vorlesen kurz an, **Fortsetzen** macht weiter; der Knopf mit dem Quadrat (**Stopp**) beendet es.

Die Karte *Wird vorgelesen · Seite …* zeigt den Text, der gerade vorgelesen wird; die schon gelesenen Wörter sind dunkler. Mit **Dem Vorlesen folgen** (der Knopf rechts, standardmässig eingeschaltet) zeigt das Dokument die Seite, die gerade vorgelesen wird. Ausschalten, um inzwischen eine andere Seite anzusehen.

Um zu einer anderen Seite zu springen, auf **Stopp** klicken, zur Seite gehen und nochmals auf **Wiedergeben** klicken. Auch eine Änderung an den Seiten des Dokuments beendet das Vorlesen.

Der Befehl **Vorlesen** startet und beendet das Vorlesen ohne den Bereich. Er hat standardmässig kein Tastenkürzel – eines lässt sich unter [Einstellungen › Tastenkürzel](/settings/shortcuts) festlegen.

## Die Stimme {#the-voice}

Der Bereich enthält **Sprache**, **Stimme**, **Tempo** (langsamer oder schneller), **Tonhöhe** (tiefer oder höher) und **Lautstärke**. Es sind dieselben Einstellungen wie unter [Einstellungen › Sprache](/settings/speech): Eine Änderung im Bereich gilt für alle Dokumente und bleibt auch nach einem Neustart erhalten.

## Einstellungen › Sprache {#settings-speech}

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Sprachausgabe](/settings/speech#voice-synthesizer) | Die Sprachausgabe des Systems, falls es mehrere anbietet – zum Beispiel Windows (WinRT) und Windows (SAPI 5) unter Windows, Speech Dispatcher unter Linux | Automatisch |
| [Gebietsschema](/settings/speech#locale) | Die Sprache und die Region der Stimme (im Bereich heisst es **Sprache**) | Automatisch |
| [Stimme](/settings/speech#voice) | Eine der Stimmen der gewählten Sprache, mit Geschlecht und Alter | Automatisch |
| [Tempo](/settings/speech#rate) | Langsamer bis schneller, von −1 bis 1; 0 ist das normale Tempo | 0 |
| [Tonhöhe](/settings/speech#pitch) | Tiefer bis höher, von −1 bis 1; 0 ist die normale Tonhöhe | 0 |
| [Lautstärke](/settings/speech#volume) | Von stumm (0) bis zur vollen Lautstärke (1) | 1 |

**Automatisch** verwendet die Sprachausgabe, die Sprache und die Stimme, die im System als Standard eingestellt sind. Jede Sprachausgabe hat eigene Sprachen und Stimmen. Eine neue Sprachausgabe oder eine neue Sprache bietet deshalb vielleicht andere Stimmen an; beim Wechsel der Sprache springt die Stimme auf «Automatisch» zurück. Eine Stimme, die nicht mehr installiert ist, erscheint als *(nicht verfügbar)*.

**Hörprobe abspielen** in der Zeile *Vorschau* spricht einen kurzen Satz mit der aktuellen Stimme und den aktuellen Einstellungen; ein Klick auf **Stopp** beendet ihn.

## Wenn nichts vorgelesen wird {#when-it-does-not-read}

| Was geschieht | Was zu tun ist |
| --- | --- |
| Das Vorlesen endet sofort, und nichts ist zu hören | Die Seiten von hier bis zum Ende haben keinen Text, wahrscheinlich sind sie ein Scan. [Text erkennen](/help/tool-convert-ocr) fügt ihnen den Text hinzu |
| Wörter werden falsch ausgesprochen | Die Stimme spricht eine andere Sprache als der Text. Eine andere **Sprache** wählen |
| Die Sprache fehlt in der Liste | In den Einstellungen des Systems eine Stimme dieser Sprache installieren, dann PDF4QT neu starten |
| *Sprachausgabe nicht verfügbar* | Das System hat keine funktionierende Sprachausgabe. Unter Linux den Speech Dispatcher installieren und starten; oder eine andere **Sprachausgabe** wählen |
| Der Text wird in einer seltsamen Reihenfolge vorgelesen | Das Dokument speichert seinen Text so, zum Beispiel in Spalten oder Tabellen |

> [!NOTE] Stimmen des Systems
> Die Stimmen kommen von der Sprachausgabe des Betriebssystems (Windows, Speech Dispatcher unter Linux, macOS). PDF4QT selbst hat keine Stimmen.
