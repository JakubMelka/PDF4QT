---
title: Allgemeine Einstellungen
category: settings
order: 12
summary: Sprache, Farbschema, der Verlauf der zuletzt geöffneten Dateien, die Seitenleiste von Dokumenten, Werkzeugvorschläge und die Suche nach Aktualisierungen.
keywords: allgemein, sprache, übersetzung, gebietsschema, farbschema, design, dunkler modus, heller modus, zuletzt geöffnet, verlauf, seitenleiste, symbolgrösse, werkzeugverlauf, vorschläge, danach weiter mit, ocr, sprachmodelle, texterkennung, aktualisierungen, nach updates suchen, general, language, translation, locale, color scheme, theme, dark mode, light mode, recent files, history, sidebar, icon size, tool history, suggestions, then continue with, ocr, language models, text recognition, updates, check for updates
related: /settings/general, /help/settings, /help/recent-files, /help/ocr-languages, /help/whats-new-and-updates
---
[Einstellungen › Allgemein](/settings/general) enthält die Einstellungen für das ganze Programm.

## Programm {#application}

| Einstellung | Auswahl | Standard |
| --- | --- | --- |
| [Sprache](/settings/general#language) | Automatisch, English, Deutsch, 한국어, Español, Čeština, 简体中文, 繁體中文, Français, Türkçe, Русский, Italiano | Automatisch |
| [Farbschema](/settings/general#color-scheme) | Automatisch, Hell, Dunkel | Automatisch |

**Sprache** ist die Sprache der Oberfläche. Um sie zu ändern, auf die Liste und dann auf die gewünschte Sprache klicken. Die Namen stehen in der jeweiligen Sprache (mit dem englischen Namen dahinter). So lässt sich die eigene Sprache auch in einer unlesbaren Oberfläche finden. Die Sprache gilt sofort in allen Fenstern, ohne Neustart; Datum, Zeit, Dateigrössen und Zahlen richten sich danach. **Automatisch** verwendet die Sprache des Systems. Hat PDF4QT keine Übersetzung für die eigene Region, nimmt es jene derselben Sprache für eine andere Region (zum Beispiel Spanisch aus Spanien für Mexiko). Danach versucht es die weiteren Sprachen, die im System eingestellt sind, und zuletzt Englisch. In der offenen Liste bewegen die Pfeiltasten nur durch die Sprachen – **Enter** drücken oder auf eine Sprache klicken, um sie zu wählen; **Esc** behält die aktuelle.

> [!NOTE] Übersetzungen
> Noch nicht übersetzte Texte erscheinen auf Englisch. Fehlt die Übersetzungsdatei einer Sprache oder ist sie beschädigt, erscheint PDF4QT auf Englisch, und die Zeile «Sprache» weist darauf hin. Die Hilfethemen erscheinen in der eigenen Sprache, wenn es eine Übersetzung gibt.

**Farbschema** wählt das helle oder das dunkle Aussehen von PDF4QT. **Automatisch** folgt dem Farbschema des Systems und wechselt mit ihm. Der Umschalter **Hell / Dunkel / Auto** unten in der Seitenleiste des Tabs «Start» ist dieselbe Einstellung. Das Farbschema ändert die Seiten der Dokumente nicht – für dunklere Seiten die [Farbmodi](/help/color-modes) verwenden.

## Dokumente {#documents}

| Einstellung | Was sie macht | Standard |
| --- | --- | --- |
| [Zuletzt geöffnete Dateien](/settings/general#recent-files) | Wie viele Dateien der Verlauf von [Zuletzt](/help/recent-files) behält (1–100) | 10 |
| [Seitenleiste beim Öffnen von Dokumenten anzeigen](/settings/general#show-sidebar-when-opening-documents) | Ein neu geöffnetes Dokument zeigt seine Seitenleiste | Ein |
| [Symbolgrösse der Seitenleiste](/settings/general#sidebar-icon-size) | Die Grösse der Knöpfe oben in der Seitenleiste eines Dokuments: Klein, Mittel, Gross oder Sehr gross | Mittel |

Wird **Zuletzt geöffnete Dateien** verringert, verschwinden die ältesten Dateien über der neuen Grenze sofort aus dem Verlauf; angeheftete Dateien bleiben immer. **Seitenleiste beim Öffnen von Dokumenten anzeigen** betrifft nur Dokumente, die später geöffnet werden – **F4** blendet die Seitenleiste des aktuellen Dokuments jederzeit ein oder aus.

## Werkzeuge {#tools}

PDF4QT zählt, welche Werkzeuge nacheinander verwendet werden. So kann *Danach weiter mit* das Werkzeug anbieten, das üblicherweise als nächstes folgt.

- [Oft danach verwendete Werkzeuge vorschlagen](/settings/general#suggest-next-tools) (standardmässig ein) schaltet das ein und aus. Ausgeschaltet erscheinen nur die Standardvorschläge, und die nacheinander verwendeten Werkzeuge werden nicht gezählt. Zuletzt verwendete Werkzeuge werden weiterhin aufgeführt.
- **Werkzeugverlauf** zeigt, wie viele Ausführungen aufgezeichnet sind. **Verlauf löschen…** fragt zuerst nach und löscht dann die Zählung; angeheftete Werkzeuge, Sammlungen und die Liste der zuletzt verwendeten Werkzeuge bleiben.

Auf diesem Computer werden nur Kennungen der Werkzeuge und Anzahlen gespeichert, nie Dateinamen oder der Inhalt von Dokumenten.

[Sprachmodelle der Texterkennung](/settings/general#text-recognition-models) zeigt, wie viele Sprachmodelle [Text erkennen](/help/tool-convert-ocr) verwenden kann. **OCR-Sprachen verwalten…** öffnet das Fenster, in dem sie sich herunterladen, importieren und entfernen lassen, siehe [Sprachen der Texterkennung](/help/ocr-languages). Die Modelle sind Dateien, keine Einstellung: *Standard wiederherstellen* lässt sie unberührt. Eine Version von PDF4QT ohne Texterkennung zeigt die Zeile mit deaktiviertem Knopf.

## Aktualisierungen {#updates}

Mit [Automatisch nach Aktualisierungen suchen](/settings/general#check-for-updates) (standardmässig ein) fragt PDF4QT einmal pro Tag bei GitHub nach, ob es eine neuere Version gibt. Die Antwort erscheint auf der Seite «Neuerungen»; nichts wird heruntergeladen oder installiert. Ausgeschaltet fragt PDF4QT nur nach einem Klick auf **Nach Updates suchen** unter «Neuerungen». Siehe [Neuerungen und Updates](/help/whats-new-and-updates).
