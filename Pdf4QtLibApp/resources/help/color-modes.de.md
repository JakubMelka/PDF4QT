---
title: Farbmodi
category: settings
order: 14
summary: Seiten umgekehrt, grau, mit hohem Kontrast, schwarzweiss oder in eigenen Farben lesen, dazu die Lesethemen und der Kontrast der Farben.
keywords: farbmodus, seitenfarben, dunkelmodus, nachtmodus, dunkle seiten, nachts lesen, umgekehrt, umkehren, invertieren, graustufen, hoher kontrast, bitonal, schwarzweiss, eigene farben, lesethema, sepia, papier, mint, bernstein, terminal, kontrast, wcag, müde augen, barrierefreiheit, color mode, page colors, dark mode, night mode, dark pages, read at night, inverted, invert, grayscale, high contrast, bitonal, black and white, custom colors, reading theme, sepia, paper, mint, amber, terminal, contrast, wcag, eye strain, accessibility
related: /settings/color-modes, /help/settings, /help/read-documents, /help/settings-viewing
---
Ein Farbmodus zeichnet die Seiten der Dokumente in anderen Farben, zum Beispiel hellen Text auf einer dunklen Seite zum Lesen in der Nacht. Er ändert nur, wie die Seiten auf dem Bildschirm aussehen: Das Dokument, seine Datei und sein Ausdruck bleiben, wie sie sind.

## Die Farben der Seiten ändern {#change-the-colors-of-the-pages}

1. In der Symbolleiste eines Dokuments auf **Ansicht** klicken.
2. Unter **Seitenfarben** eine Karte anklicken: **Normal**, **Umgekehrt**, **Graustufen**, **Hoher Kontrast**, **Bitonal** oder **Eigene Farben**. Die Seiten ändern sich sofort.
3. Um die Farben des Modus «Eigene Farben» zu wählen, [Einstellungen › Farbmodi](/settings/color-modes#preset) öffnen und ein Lesethema anklicken, zum Beispiel **Sepia** oder **Nacht**.

Um zu den Farben des Dokuments zurückzukehren, auf **Normal** klicken.

Dieselben Modi stehen unter [Einstellungen › Farbmodi](/settings/color-modes#color-mode). Beide Orte sind dieselbe Einstellung: Der Modus gilt sofort für alle geöffneten Dokumente und bleibt für den nächsten Start erhalten.

## Die Modi {#the-modes}

| Modus | Wirkung |
| --- | --- |
| Normal | Die Farben des Dokuments |
| Umgekehrt | Jede Farbe wird umgekehrt: Weisse Seiten werden schwarz, schwarzer Text wird weiss |
| Graustufen | Jede Farbe wird ein Grauton |
| Hoher Kontrast | Helle Teile werden heller und dunkle Teile dunkler; die Farben bleiben |
| Bitonal | Jeder Teil wird rein schwarz oder rein weiss, wie bei einem Fax |
| Eigene Farben | Die Seiten werden in zwei selbst gewählten Farben gezeichnet – der Seitenfarbe und der Textfarbe |

Jeder Modus kann unter [Einstellungen › Tastenkürzel](/settings/shortcuts) ein Tastenkürzel bekommen; die ersten zwei heissen dort **Normale Farben** und **Umgekehrte Farben**.

Kommentare (Markierungen, Notizen, Stempel) werden mit der Seite umgefärbt. Um sie auf der umgefärbten Seite in ihren eigenen Farben zu sehen, unter «Einstellungen › Anzeige» die Option [Farben von Kommentaren anpassen](/settings/viewing#adjust-colors-of-annotations) ausschalten.

## Eigene Farben und die Lesethemen {#custom-colors-and-the-reading-themes}

Im Modus **Eigene Farben** nehmen die dunklen Teile einer Seite die Textfarbe an, die hellen Teile die Seitenfarbe, und die Töne dazwischen werden aus beiden gemischt. Bilder behalten ihre Formen; nur ihre Farben werden auf den Bereich zwischen den beiden Farben übertragen.

Die Karten unter [Vorgabe](/settings/color-modes#preset) sind fertige Farbpaare. Ein Klick auf eine Karte schaltet den Modus auf «Eigene Farben» und verwendet ihre Farben:

| Lesethema | Seite | Text |
| --- | --- | --- |
| Papier | Weiss | Tintenschwarz |
| Sepia | Sepia | Sepiabraun |
| Sanftes Grau | Sanftes Grau | Anthrazit |
| Mint | Mint | Waldgrün |
| Nacht | Nachtblau | Silber |
| Schwarz | Schwarz | Gebrochenes Weiss |
| Terminal | Fast schwarz | Terminalgrün |
| Bernstein | Fast schwarz | Bernstein |
| Hoher Kontrast | Schwarz | Gelb |
| Benutzerdefiniert… | Eigene Farbe | Eigene Farbe |

Bernstein ist der Standard. Für ein eigenes Paar unter [Textfarbe](/settings/color-modes#text-color) oder [Seitenfarbe](/settings/color-modes#page-color) eine Farbe wählen – die Vorgabe wechselt zu **Benutzerdefiniert…**. Ein Klick auf **Benutzerdefiniert…** behält die beiden gerade eingestellten Farben, so lässt sich ein Lesethema weiter anpassen. Die Wahl eines anderen Lesethemas ersetzt beide Farben durch sein Paar – das eigene Paar bleibt nicht erhalten.

**Vorschau** zeigt eine Beispielseite in den gewählten Farben. **Kontrast** sagt, wie gut sich der Text auf der Seite lesen lässt, gemessen nach den Regeln der Web Content Accessibility Guidelines (WCAG):

| Kontrast | Urteil | Bedeutung |
| --- | --- | --- |
| 7 : 1 und mehr | Ausgezeichnet | Auch für Menschen mit Sehschwäche gut lesbar |
| 4.5 : 1 bis 7 : 1 | Gut | In Ordnung für normalen Text |
| 3 : 1 bis 4.5 : 1 | Niedrig | Nur für grosse Überschriften; Kleingedrucktes ermüdet |
| Weniger als 3 : 1 | Schlecht | Schwer lesbar – andere Farben wählen |

## Anpassungen der Modi {#mode-adjustments}

Diese zwei Einstellungen stehen unten in [Einstellungen › Farbmodi](/settings/color-modes):

| Einstellung | Verwendet von | Wirkung | Standard |
| --- | --- | --- | --- |
| [Stärke des hohen Kontrasts](/settings/color-modes#high-contrast-strength) | Hoher Kontrast | Wie stark der Kontrast erhöht wird (1–100). Bei 1 ändert sich die Seite kaum; je höher der Wert, desto näher kommen die hellen und dunklen Teile an Weiss und Schwarz | 10 |
| [Schwellenwert für Schwarzweiss](/settings/color-modes#black-and-white-threshold) | Bitonal | Teile, die heller sind als der Schwellenwert (0–255), werden weiss, dunklere schwarz. Ein höherer Wert macht mehr von der Seite schwarz | 128 |

Verschwindet dünner grauer Text im Modus «Bitonal», den Schwellenwert erhöhen. Bei Bildern wird der Schwellenwert für jedes Bild automatisch bestimmt.

> [!TIP] Dunkle Seiten in einem dunklen Fenster
> Das [Farbschema](/settings/general#color-scheme) macht das Fenster von PDF4QT dunkel, aber nicht die Seiten. Für dunkle Seiten «Umgekehrt» oder ein dunkles Lesethema wie «Nacht» oder «Schwarz» wählen.

Um die Farben in der Datei selbst zu ändern, die Werkzeuge [Bilder in Graustufen umwandeln](/help/tool-optimize-grayscale) oder [In Schwarz-Weiss umwandeln](/help/tool-optimize-bitonal) verwenden.
