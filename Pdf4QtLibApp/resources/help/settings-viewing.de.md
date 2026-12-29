---
title: Einstellungen › Anzeige
category: settings
order: 13
summary: Wie Seiten gezeichnet werden, wie das Mausrad sie scrollt, die Lupe, der Text gedruckter Seiten und die Ansicht, mit der ein Dokument öffnet.
keywords: anzeige, anzeigen, darstellung, rendern, kantenglättung, antialiasing, glätten, text, bilder, kommentare, zuschnittrahmen, ebenen, optionaler inhalt, logische pixel, zoom, bildschirmskalierung, dpi, scrollen, mausrad, geschwindigkeit, lupe, vergrösserungsglas, drucken, echter text, seitenleiste, bereich, gliederung, anfangsansicht, seitenmodus, seitenlayout, erste seite, viewing, display, rendering, smooth, pictures, images, annotations, crop box, layers, optional content, logical pixels, display scaling, scrolling, mouse wheel, speed, magnifier, loupe, print, real text, sidebar, panel, outline, initial view, page mode, page layout, first page
related: /settings/viewing, /help/settings, /help/read-documents, /help/color-modes
---
[Einstellungen › Anzeige](/settings/viewing) legt fest, wie die Seiten der Dokumente am Bildschirm gezeichnet werden. Eine Änderung gilt sofort für jedes offene Dokument (nur die Einstellung in der Gruppe [Dokumente](#documents) wartet auf das nächste geöffnete Dokument); die Dokumente selbst werden nicht verändert.

## Seitenanzeige {#page-display}

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Antialiasing](/settings/viewing#antialiasing) | Glättet die Kanten von Linien, Formen und anderer Vektorgrafik | Ein |
| [Text-Antialiasing](/settings/viewing#text-antialiasing) | Glättet die Kanten der Buchstaben | Ein |
| [Bilder glätten](/settings/viewing#smooth-pictures) | Bilder werden mit einem hochwertigen Verfahren skaliert und sind nicht gezackt, wenn der Zoom von ihrer Auflösung abweicht | Ein |
| [Kommentare anzeigen](/settings/viewing#display-annotations) | Zeigt Kommentare, Hervorhebungen, Stempel, Links und Formularfelder über den Seiten | Ein |
| [Farben von Kommentaren anpassen](/settings/viewing#adjust-colors-of-annotations) | Ein [Farbmodus](/help/color-modes) färbt auch die Kommentare um, nicht nur die Seite | Ein |
| [Auf Zuschnittrahmen begrenzen](/settings/viewing#clip-to-crop-box) | Blendet den Inhalt ausserhalb des Zuschnittrahmens aus (des sichtbaren Bereichs, auf den die Seite zugeschnitten ist), zum Beispiel Druckermarken | Ein |
| [Optionalen Inhalt ignorieren](/settings/viewing#ignore-optional-content) | Zeigt den Inhalt aller Ebenen, auch der ausgeschalteten | Aus |
| [Beim Zoomen logische Pixel verwenden](/settings/viewing#use-logical-pixels-when-zooming) | Der Zoom 100 % richtet sich nach der Bildschirmskalierung des Systems | Ein |

Das Antialiasing nur ausschalten, wenn scharfe, ungeglättete Kanten gewünscht sind oder das Zeichnen auf einem schwachen Computer zu langsam ist – die Seiten sehen dann gröber aus.

**Kommentare anzeigen** ist dieselbe Einstellung wie **Kommentare anzeigen** im Bereich «Ansicht» eines Dokuments. Ausgeblendete Kommentare bleiben im Dokument; sie werden nur nicht gezeichnet.

Ist **Beim Zoomen logische Pixel verwenden** ausgeschaltet, zeigt der Zoom 100 % eine Seite in ihrer echten Grösse, gemessen am Bildschirm (wenn dieser seine Grösse meldet), unabhängig von der Bildschirmskalierung.

**Optionalen Inhalt ignorieren** ist nützlich für technische Zeichnungen und Karten, deren Ebenen standardmässig ausgeblendet sind. Ohne diese Einstellung lassen sich einzelne Ebenen im Bereich **Ebenen** der Seitenleiste ein- und ausschalten, siehe [Lesezeichen und Seitenleiste](/help/bookmarks).

## Scrollen {#scrolling}

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Sanftes Scrollen mit dem Mausrad](/settings/viewing#smooth-mouse-wheel-scrolling) | Die Seiten gleiten beim Drehen des Mausrads, statt zu springen | Ein |
| [Radgeschwindigkeit horizontal](/settings/viewing#horizontal-wheel-speed) | Wie weit ein Schritt des Rads zur Seite scrollt (10–400 %) | 100 % |
| [Radgeschwindigkeit vertikal](/settings/viewing#vertical-wheel-speed) | Wie weit ein Schritt des Rads nach oben und unten scrollt (10–400 %) | 100 % |

Eine Geschwindigkeit von 200 % scrollt doppelt so weit wie üblich, 50 % halb so weit. Die horizontale Geschwindigkeit gilt für ein kippbares Mausrad, für ein Touchpad und für das Mausrad bei gedrückter Taste **Shift**. Das Mausrad bei gedrückter Taste **Ctrl** zoomt die Seiten.

## Lupe {#magnifier}

Die Lupe ist ein rundes Glas, das die Seiten unter dem Mauszeiger vergrössert. Im Bereich «Ansicht» eines Dokuments mit **Lupe** einschalten.

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Lupengrösse](/settings/viewing#magnifier-size) | Der Durchmesser des Glases (50–400 px) | 100 px |
| [Lupenzoom](/settings/viewing#magnifier-zoom) | Wie viel Mal das Glas vergrössert (1.0–10.0×) | 2.0× |

## Drucken und Export {#printing-and-export}

[Text als echten Text drucken](/settings/viewing#draw-text-as-real-text) (standardmässig aus) druckt den Text der Seiten als Text, nicht als gezeichnete Formen. Der Text bleibt dann auswählbar in den Dateien von Druckern, die Text beibehalten, zum Beispiel von einem PDF-Drucker. Eine im Dokument eingebettete Schrift wird verwendet, wenn es geht; sonst ersetzt sie eine ähnliche Schrift des Systems, einige Buchstaben können also anders aussehen als am Bildschirm. Die Seiten am Bildschirm ändern sich nicht.

## Dokumente {#documents}

Der Autor eines Dokuments kann festlegen, wie es sich öffnet. [Dokument so öffnen, wie vom Autor festgelegt](/settings/viewing#open-a-document-the-way-its-author-chose) (standardmässig ein) befolgt diese Wahl, wenn das Dokument zum ersten Mal geöffnet wird:

- den Bereich der Seitenleiste – **Gliederung**, **Miniaturen**, **Ebenen** oder **Anhänge**,
- die Seite und ihren Zoom, zum Beispiel die dritte Seite, ins Fenster eingepasst,
- das Seitenlayout, zum Beispiel zwei Seiten nebeneinander mit dem Titelblatt allein.

Ein Dokument, das nichts vorgibt, öffnet sich wie üblich: auf der ersten Seite, in einer langen Spalte, an die Fensterbreite angepasst und mit **Miniaturen**. Dasselbe gilt, wenn die Vorgabe beschädigt ist oder das Dokument im gewünschten Bereich nichts enthält. Die Einstellung ausschalten, um jedes Dokument so zu öffnen. Sonst geschieht beim Öffnen eines Dokuments nichts: Ein Link, ein Programm oder ein Skript, das der Autor für das Öffnen hinterlegt hat, wird nie gestartet.

Die eigene Wahl ist wichtiger: Ein schon einmal geöffnetes Dokument kommt mit der zuletzt verwendeten Seite und Ansicht zurück, solange es in der Liste [Zuletzt geöffnete Dateien](/help/recent-files) steht, und eine auf der [Kommandozeile](/help/open-documents) angegebene Seite erscheint in der üblichen Ansicht. Das Dokument bestimmt nur, welcher Bereich sichtbar ist. Ob die Seitenleiste überhaupt erscheint, hängt von **Seitenleiste beim Öffnen von Dokumenten anzeigen** unter [Einstellungen › Allgemein](/settings/general#show-sidebar-when-opening-documents) und von **F4** ab.
