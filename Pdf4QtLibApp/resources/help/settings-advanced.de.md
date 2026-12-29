---
title: Erweiterte Einstellungen
category: settings
order: 18
summary: Rendering-Engine, Threads, Zwischenspeicher, Qualität der Farbverläufe und Optionen für Entwickler.
keywords: erweitert, leistung, geschwindigkeit, langsam, speicher, arbeitsspeicher, rendering-engine, darstellung, prozessor, prozessorkerne, im voraus laden, zwischenspeicher, aufbereitete seiten, miniaturen, schriften, farbverlauf, netz, farbtoleranz, entwickler, fehlersuche, textblöcke, textzeilen, zeichnungszeit, advanced, performance, speed, slow, memory, ram, rendering engine, renderer, blend2d, qpainter, threads, multithreading, cpu, prefetch, cache, compiled pages, thumbnails, fonts, shading, gradient, mesh, color tolerance, developer, debug, text blocks, text lines, render time
related: /settings/advanced, /help/settings, /help/settings-viewing, /help/document-properties
---
[Einstellungen › Erweitert](/settings/advanced) stimmt den Teil des Programms ab, der die Seiten zeichnet. Die Standardwerte passen für fast jeden Computer und jedes Dokument. Ändern lohnt sich, wenn die Seiten zu langsam erscheinen, wenn PDF4QT zu viel Speicher braucht oder wenn eine Seite falsch aussieht und der Grund gesucht wird.

## Was zuerst versuchen {#what-to-try-first}

| Problem | Versuch |
| --- | --- |
| Das Scrollen ist langsam | **Cache für aufbereitete Seiten** vergrössern; bei **Multithreading-Strategie** den Wert **Multithreading (maximale Threads)** wählen |
| PDF4QT braucht zu viel Speicher | **Cache für aufbereitete Seiten** verkleinern; weniger Dokumente offen haben |
| Andere Programme sind langsam, während PDF4QT zeichnet | **Ein Thread** bei **Multithreading-Strategie** |
| Eine Seite sieht falsch aus | **QPainter** bei **Rendering-Engine**, dann vergleichen |
| Ein Farbverlauf hat sichtbare Streifen | Eine kleinere **Farbtoleranz** |

Hilft eine Änderung nicht, sie mit **Standard wiederherstellen** zurücknehmen.

## Rendering-Engine {#rendering-engine}

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Rendering-Engine](/settings/advanced#rendering-engine) | Womit die Seiten gezeichnet werden: QPainter, Blend2D – mehrere Threads oder Blend2D – ein Thread | Blend2D – mehrere Threads |
| [Multithreading-Strategie](/settings/advanced#multithreading-strategy) | Wie viele Prozessorkerne die Seiten vorbereiten: Ein Thread, Multithreading (Lastenausgleich) oder Multithreading (maximale Threads) | Multithreading (Lastenausgleich) |
| [Seiten im Voraus laden](/settings/advanced#prefetch-pages) | Bereitet die nächsten Seiten im Voraus vor, damit das Scrollen nicht auf sie warten muss | Ein |

**Blend2D** zeichnet schnell und in hoher Qualität; mit *mehrere Threads* zeichnen mehrere Prozessorkerne gleichzeitig an einer Seite. **QPainter** ist die Zeichentechnik des Qt-Frameworks. Sieht eine Seite mit der Standard-Engine falsch aus, QPainter oder Blend2D – ein Thread versuchen. Stimmt die Seite dann, das Dokument bitte melden.

Die **Multithreading-Strategie** gilt für das ganze Programm:

- **Ein Thread** bereitet eine Seite nach der anderen vor und erledigt die Arbeit an einer Seite in einem einzigen Thread. Die Seiten erscheinen langsamer, aber der Computer hat mehr Kraft für anderes übrig.
- **Multithreading (Lastenausgleich)** bereitet mehrere Seiten gleichzeitig auf mehreren Prozessorkernen vor.
- **Multithreading (maximale Threads)** teilt auch die Arbeit an einer einzelnen Seite auf Threads auf. Das ist bei komplizierten Seiten am schnellsten, beschäftigt aber alle Kerne.

**Seiten im Voraus laden** kostet ein wenig Prozessorzeit und Speicher; auf einem sehr schwachen Computer ausschalten.

## Cache {#cache}

Seiten werden zuerst *aufbereitet* – in eine Liste von Zeichenschritten übersetzt – und dann gezeichnet. Die aufbereiteten Seiten, die Bilder der Miniaturen und die Schriften bleiben im Speicher. So erscheinen die Seiten beim Zurückblättern sofort.

| Einstellung | Was aufbewahrt wird | Standard | Bereich |
| --- | --- | --- | --- |
| [Cache für aufbereitete Seiten](/settings/advanced#compiled-page-cache-size) | Speicher für die aufbereiteten Seiten | 524'288 kB (512 MB) | 65'536 kB – 16'777'216 kB |
| [Cachegrösse für Miniaturbilder](/settings/advanced#thumbnail-image-cache-size) | Speicher für die Bilder der Miniaturen | 65'536 kB (64 MB) | 1'024 kB – 1'048'576 kB |
| [Höchstzahl Schriften im Cache](/settings/advanced#cached-font-limit) | Die Anzahl Schriften, die bereitgehalten werden | 32 | 8 – 1024 |
| [Beschränkung für zwischengespeicherte instanzierte Schriftarten](/settings/advanced#cached-instanced-font-limit) | Die Anzahl Schriften, die in einer bestimmten Grösse bereitgehalten werden | 128 | 16 – 4096 |

Grössere Caches beschleunigen das Hin- und Herscrollen, brauchen aber mehr Speicher. Die Werte verkleinern, wenn der Computer wenig Speicher hat oder viele grosse Dokumente offen bleiben. Passt eine aufbereitete Seite nicht in den ganzen Cache für aufbereitete Seiten, wird das als Darstellungsproblem gemeldet, mit der Bitte, den Cache zu vergrössern. Ein Cache für Miniaturen unter 16 MB wirkt wie 16 MB.

## Farbverläufe {#shading}

Farbverläufe sind weiche Übergänge zwischen Farben auf einer Seite. Einige werden als Netz aus kleinen Dreiecken gezeichnet; diese Einstellungen wägen Qualität und Geschwindigkeit gegeneinander ab.

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Bevorzugtes Netzauflösungsverhältnis](/settings/advanced#preferred-mesh-resolution-ratio) | Die übliche Grösse eines Dreiecks als Teil der Seite: 0.02 einer A4-Seite (297 mm) sind etwa 6 mm | 0.020 |
| [Minimales Netzauflösungsverhältnis](/settings/advanced#minimal-mesh-resolution-ratio) | Das kleinste Dreieck; kleinere Dreiecke entstehen nie | 0.005 |
| [Farbtoleranz](/settings/advanced#color-tolerance) | Wie stark sich die Farben an den Ecken eines Dreiecks unterscheiden dürfen, bevor es geteilt wird | 0.010 |

Kleinere Werte geben weichere Verläufe, aber das Zeichnen dauert länger. Zeigt ein Verlauf sichtbare Stufen oder Streifen, die Farbtoleranz oder das bevorzugte Verhältnis verkleinern. Erscheinen Seiten mit Verläufen zu langsam, die Werte vergrössern.

## Entwickler {#developer}

Diese Optionen helfen herauszufinden, warum eine Seite langsam gezeichnet wird oder warum ihr Text in einer unerwarteten Reihenfolge ausgewählt, durchsucht oder vorgelesen wird.

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Entwicklermodus](/settings/advanced#developer-mode) | Macht die drei Optionen darunter verfügbar und zeigt Muster der geplanten Video-Anleitungen auf der Seite [Support](/support) und in der Suche | Aus |
| [Zeigt die Kompilierungs-/Zeichnungszeit der Seite an](/settings/advanced#display-page-compile-draw-time) | Schreibt auf jede Seite, wie lange das Aufbereiten und das Zeichnen gedauert haben | Aus |
| [Textblöcke anzeigen](/settings/advanced#display-text-blocks) | Umrahmt die Textblöcke, die PDF4QT auf den Seiten gefunden hat | Aus |
| [Textzeilen anzeigen](/settings/advanced#display-text-lines) | Umrahmt die Textzeilen, die PDF4QT auf den Seiten gefunden hat | Aus |

Die drei Optionen lassen sich nur ändern, wenn der **Entwicklermodus** eingeschaltet ist, und sie wirken nur so lange. Die Rahmen und Zeiten erscheinen nur auf dem Bildschirm, nie im Dokument oder im Druck. Siehe auch *Darstellungsprobleme* unter [Dokumenteigenschaften, Links und Darstellungsprobleme](/help/document-properties).
