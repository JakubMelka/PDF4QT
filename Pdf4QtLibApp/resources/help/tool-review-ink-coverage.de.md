---
title: Farbauftrag
category: tools
order: 85
summary: Wie viel von jeder Druckfarbe die Seiten brauchen.
keywords: farbauftrag, farbdeckung, farbverbrauch, tintenverbrauch, toner, tac, tic, gesamtfarbauftrag, cmyk-deckung, druckkosten, preis des drucks, druckfarben, sonderfarbe, druckvorstufe, ink coverage, ink usage, ink consumption, total area coverage, total ink, cmyk coverage, print cost, price of printing, inks, spot color, prepress
related: /tools/review.ink-coverage, /tools/review.output-preview, /tools/review.soft-proof, /help/tools
---
«Farbauftrag» misst, wie viel von jeder Druckfarbe die Seiten beim Drucken brauchen: Cyan, Magenta, Gelb, Schwarz und jede Sonderfarbe. Damit lassen sich die Druckkosten schätzen oder Seiten mit zu viel Farbe finden. Am Dokument ändert sich nichts.

Um auf der Seite zu sehen, wo die Farbe ist, die [Ausgabevorschau](/help/tool-review-output-preview) verwenden.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Farbauftrag** wählen. Oder **Ctrl+K** drücken, *farbauftrag* tippen und das Dokument auf der Seite des Werkzeugs wählen.
2. Links die Seiten wählen: alle oder zum Beispiel nur einen Bereich. Siehe [Seiten wählen](/help/tools#choose-pages).
3. Auf **Farbauftrag berechnen** klicken. Die fertigen Seiten erscheinen in der Tabelle, während die anderen noch gemessen werden.
4. Die Tabelle lesen: eine Zeile pro Seite, zwei Spalten pro Druckfarbe. Die Zeile **Gesamt** und der Bereich **Total pro Druckfarbe** rechts enthalten die Summen.
5. Um die Zahlen anderswo zu verwenden, auf **Exportieren** klicken und **CSV-Tabelle** (für eine Tabellenkalkulation wie Excel oder LibreOffice Calc), **Text**, **HTML** oder **XML** wählen. Den Dateinamen eingeben und auf **Datei speichern** klicken.
6. **Schliessen** führt zurück zum Dokument. Die Tabelle bleibt nicht erhalten, also vorher exportieren, wenn sie später noch gebraucht wird.

### Was die Zahlen bedeuten {#what-the-numbers-mean}

| Wert | Was er sagt |
| --- | --- |
| **mm²** | Die Fläche der Druckfarbe, gewichtet nach ihrer Stärke: 10 mm², mit 50 % einer Druckfarbe gedruckt, zählen als 5 mm². Gemessen wird über die ganze Seite |
| **%** | Der Teil der Seite, den die Druckfarbe bedeckt. 100 % wäre eine Seite voll mit dieser Farbe. Es zählt nur die Fläche innerhalb des Endformats – die Grösse der fertigen Seite nach dem Schneiden – oder innerhalb des Zuschnittrahmens (der sichtbaren Seite), wenn das Dokument kein Endformat hat |
| **Gesamt** | Die Summe der Flächen aller gemessenen Seiten. Der Wert in % ist der Anteil der Druckfarbe auf allen diesen Seiten zusammen |
| **Maximaler Farbauftrag** | Die höchste Summe aller Druckfarben an einem einzigen Punkt, und die Seite, auf der er liegt. Vier Druckfarben in voller Stärke übereinander ergeben 400 % |

**Maximaler Farbauftrag** ist für die Druckerei wichtig: Zu viel Farbe an einer Stelle trocknet nicht und verschmiert. Die Druckerei nach ihrem Grenzwert fragen (oft *TAC* oder *total area coverage* genannt). Um die Stellen über dem Grenzwert zu sehen, in der [Ausgabevorschau](/help/tool-review-output-preview) den Modus **Farbauftragswarnung** verwenden.

Eine normale Seite mit schwarzem Text hat nur wenige Prozent Schwarz und sonst nichts. Hat eine solche Seite auch Cyan, Magenta und Gelb, ist ihr schwarzer Text aus vier Druckfarben gemischt – das ist teurer und oft ein Fehler.

### Was gemessen wird {#what-is-measured}

- Die vier **Prozessfarben** (Cyan, Magenta, Gelb und Schwarz, die Druckfarben des gewöhnlichen Farbdrucks) und jede **Sonderfarbe** der gewählten Seiten – eine fertig gemischte Farbe mit eigenem Namen, zum Beispiel für ein Logo. Höchstens 26 Sonderfarben haben eigene Spalten; die übrigen werden in die Prozessfarben umgerechnet. **Nicht gemessen** unter **Zusammenfassung** sagt, wie viele es sind, und ein Hinweis nennt ihre Namen.
- Farben, die nicht aus Druckfarben bestehen, etwa die RGB-Farben von Fotos, werden zuerst in die Prozessfarben umgerechnet, mit den Profilen der [Farbverwaltung](/help/color-management).
- Die Seite, wie sie gedruckt wird: mit den Kommentaren, die gedruckt werden, und den Ebenen, die im Druck sichtbar sind.

### Stoppen und neu berechnen {#stop-and-calculate-again}

**Stopp** (oder Esc) beendet die Berechnung, die Tabelle behält die bis dahin fertigen Seiten. **Neu berechnen** beginnt immer von vorne.

Ändert sich das Dokument oder die Auswahl der Seiten, meldet das Werkzeug, dass die Tabelle veraltet ist. Bis dahin ist **Neu berechnen** grau, weil das Ergebnis dasselbe wäre.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| **Farbauftrag berechnen** ist grau, *Zuerst die Seitenauswahl korrigieren* | Der Bereich links enthält eine Seite, die es im Dokument nicht gibt, oder es bleibt keine Seite übrig. Korrigieren oder **Alle** wählen |
| *Seite … wurde mit Fehlern dargestellt* | Ein Teil der Seite ist beschädigt. Die Seite ist gemessen und in den Summen enthalten, aber ihre Werte können vom Druck abweichen |
| *Seite … kann nicht dargestellt werden* | Die Seite ist zu stark beschädigt, um gemessen zu werden. In den Summen fehlt sie |
| Die Zahlen weichen von denen eines anderen Programms ab | Ein anderes Programm misst vielleicht eine andere Fläche der Seite oder verwendet ein anderes Farbprofil. Das Profil der Druckfarben in der [Farbverwaltung](/help/color-management) vergleichen |

Auch ein gesperrtes Dokument und ein Dokument mit Einschränkungen lassen sich messen.

### Befehlszeile {#command-line}

`pdftool ink-coverage input.pdf` schreibt dieselbe Tabelle.

### Assistenten {#assistants}

Ein KI-Assistent kann die Druckfarben messen und die Tabelle speichern, siehe [Was Assistenten können](/help/ai-tools).
