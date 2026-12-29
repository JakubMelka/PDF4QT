---
title: Alles durchsuchen
category: getting-started
order: 30
summary: Ein Suchfeld für Werkzeuge, Befehle, Einstellungen, Seiten, Dokumente und das Benutzerhandbuch, und die Suche nach einem Wort in einem Dokument.
keywords: suche, suchen, finden, ctrl+k, ctrl+enter, ctrl+f, f3, befehl, ergebnisse, treffer, schnellsuche, im dokument suchen, wort suchen, text suchen, regulärer ausdruck, regex, platzhalter, ganze wörter, gross-/kleinschreibung, keine treffer, search, find, ctrl+k, ctrl+enter, ctrl+f, f3, command, results, quick search, search in document, find in document, find a word, find text, regular expression, regex, wildcards, whole words, match case, no results
related: /help/keyboard-shortcuts, /help/settings, /help/annotations, /help/tool-convert-ocr
---
PDF4QT hat zwei Suchen. **Ctrl+K** durchsucht das Programm: Werkzeuge, Befehle, Einstellungen, Seiten, die eigenen Dokumente und dieses Handbuch. **Ctrl+F** sucht einen Text im offenen Dokument, siehe [In einem Dokument suchen](#search-in-a-document).

Das Feld der ersten Suche, *Werkzeuge, Dokumente oder Hilfe suchen…*, steht oben rechts auf den Seiten des Tabs «Start» und des Tabs «Hilfe».

## Was durchsucht wird {#what-is-searched}

| Gruppe | Ergebnisse |
| --- | --- |
| Werkzeuge | Die Werkzeuge aus der Übersicht, nach Name, Beschreibung und Stichwörtern |
| Befehle | Befehle des Fensters mit ihren Tastenkürzeln, zum Beispiel *Neuer Tab*. Ein Klick führt den Befehl aus. Befehle eines Dokuments, zum Beispiel *Drucken…*, stehen hier nicht: dafür die Symbolleiste im Tab des Dokuments verwenden. Alle Tastenkürzel stehen unter [Einstellungen › Tastenkürzel](/settings/shortcuts) |
| Einstellungen | Einzelne Einstellungen und die anderen Zeilen der Einstellungen, zum Beispiel *Werkzeugverlauf*; ein Ergebnis öffnet den passenden Bereich und springt zur Zeile |
| Seiten | Die Seiten von PDF4QT, zum Beispiel *Zuletzt*, *Neuerungen*, *Über* oder *Support*, die Bereiche der Einstellungen und die eigenen [Werkzeugsammlungen](/help/tool-collections). Eine Seite wird auch über Wörter gefunden, die ihren Zweck beschreiben: *version* findet *Über*, *bug* findet *Support* |
| Dokumente | Die zuletzt geöffneten und die angehefteten Dokumente, nach Name und Ordner – nicht nach dem Text darin |
| Hilfe | Themen und Abschnitte dieses Handbuchs |

Die Ergebnisse behalten diese Reihenfolge der Gruppen. Nur wenn der ganze Name einer Seite eingetippt ist, zum Beispiel *über*, kommen die Seiten zuerst, und **Enter** öffnet die Seite. Ein Werkzeug, ein Befehl oder eine Einstellung mit demselben Namen bleibt über der Seite: *öffnen* bietet zuerst den Befehl *Öffnen…* an.

## Die Suche verwenden {#use-the-search}

1. **Ctrl+K** drücken oder auf das Suchfeld klicken. Im Tab eines Dokuments wechselt **Ctrl+K** zum Tab «Start».
2. Ein paar Wörter eintippen. Die Ergebnisse erscheinen schon beim Tippen.
3. Ein Ergebnis mit der Maus wählen, oder mit **Auf** und **Ab** dorthin gehen und **Enter** drücken. **Esc** schliesst die Liste.

**Ctrl+Enter** oder der Link *Alle … Ergebnisse anzeigen* unten in der Liste öffnet alle Ergebnisse auf einer eigenen Seite. Dort zeigen die Filterknöpfe nur eine Gruppe, und **Alle anzeigen (n)** bei einer Gruppe listet alle ihre Ergebnisse auf.

Wenn nichts passt, bietet die Seite mit den Ergebnissen **Benutzerhandbuch durchsuchen** und **Überall suchen** an. Die Suche findet ein Wort auch über seinen Anfang und mit einem Tippfehler; Gross- und Kleinschreibung und Akzente spielen keine Rolle.

> [!TIP] Einstellungen über ihren Namen finden
> Der Bereich einer Einstellung muss nicht bekannt sein. Den Namen der Einstellung eintippen, zum Beispiel *farbschema*, und das Ergebnis öffnet den richtigen Bereich der Einstellungen.

## In einem Dokument suchen {#search-in-a-document}

Ein offenes Dokument hat rechts in seiner Symbolleiste ein eigenes Suchfeld *Im Dokument suchen…*.

1. **Ctrl+F** drücken oder auf das Suchfeld klicken.
2. Einen Text eintippen und **Enter** drücken. In der Seitenleiste öffnet sich der Bereich *Suchergebnisse* mit jeder Fundstelle, ihrer Seite und der Zeile rundherum; auf den Seiten sind die Fundstellen hervorgehoben.
3. **F3** oder **Enter** drücken für den nächsten Treffer, **Shift+F3** für den vorherigen, oder in der Liste auf einen Treffer klicken. Die Statusleiste zeigt *Treffer 3 von 12*.
4. Im Suchfeld **Esc** drücken, um die Suche zu beenden.

Der Knopf **×** des Bereichs blendet die Ergebnisse nur aus: Die Fundstellen bleiben hervorgehoben, und das Symbol **Suchergebnisse** (das letzte der Seitenleiste), **Enter** im Suchfeld oder **Ctrl+F** zeigen sie wieder an.

> [!TIP] Nochmals suchen
> **F3** sucht den Text im Suchfeld, wenn es noch keine Ergebnisse gibt. Nach dem Eintippen geht also auch F3 statt Enter.

### Optionen {#options}

Die Knöpfe über den Ergebnissen ändern, wie der Text verglichen wird. Die Suche läuft sofort neu.

| Option | Was sie bewirkt |
| --- | --- |
| Gross-/Kleinschreibung | Gross- und Kleinbuchstaben werden unterschieden |
| Ganze Wörter | Der Text wird nur als ganzes Wort gefunden, nicht in einem längeren Wort |
| Platzhalter | `*` steht für beliebig viele Zeichen eines Wortes und `?` für ein Zeichen, zum Beispiel findet `rev*` die Wörter *revenue* und *review* |
| Regex | Der Text ist ein regulärer Ausdruck (ein Suchmuster für Fachleute), zum Beispiel findet `20\d\d` die Jahre 2000 bis 2099 |

**Regex** und **Platzhalter** lassen sich nicht zusammen einschalten.

### Gefundenes markieren {#mark-what-you-found}

**Als Kommentare markieren…** unter den Ergebnissen versieht die gefundenen Texte mit einer Markierung oder einer anderen Kennzeichnung, siehe [Ein Dokument kommentieren](/help/annotations#mark-search-results). Um einen Namen überall zu schwärzen, gibt es [Inhalt schwärzen](/help/tool-protect-redact).

### Wenn nichts gefunden wird {#when-nothing-is-found}

- *Keine Treffer für «…»*: die Schreibweise prüfen, oder **Gross-/Kleinschreibung** und **Ganze Wörter** ausschalten.
- *Der Suchtext ist ungültig*: Der Text ist kein gültiger Ausdruck. **Regex** ausschalten, um ihn so zu suchen, wie er dasteht.
- Die Seite ist vielleicht ein Scan. Eine gescannte Seite ist ein Bild und hat keinen Text, der sich finden lässt. [Text erkennen](/help/tool-convert-ocr) fügt solchen Seiten eine unsichtbare Textebene hinzu; danach findet die Suche auch ihre Wörter.

Die erste Suche in einem Dokument liest den Text aller Seiten; bei einem grossen Dokument zeigt der Bereich den Fortschritt an. Die nächsten Suchen sind schnell. Findet eine Suche mehr als 100’000 Fundstellen, werden nur die ersten 100’000 angezeigt – nach einem längeren Text suchen, um die anderen zu finden.
