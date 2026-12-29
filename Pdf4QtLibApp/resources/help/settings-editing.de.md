---
title: Einstellungen zum Bearbeiten
category: settings
order: 15
summary: Der Rückgängig-Verlauf, der Name in neuen Kommentaren, das Hervorheben von Formularfeldern und die Markierleiste.
keywords: bearbeiten, rückgängig, wiederholen, verlauf, schritte, speicher, autor, name, anonym, datenschutz, benutzername, kommentare, formulare, formularfelder, hervorheben, pflichtfelder, schreibgeschützt, markierleiste, auswahl, editing, undo, redo, history, steps, memory, author, anonymous, privacy, user name, annotations, forms, form fields, highlight, required fields, read only, markup bar, selection
related: /settings/editing, /help/settings, /help/annotations, /help/forms
---
Unter [Einstellungen › Bearbeiten](/settings/editing) steht alles, was das Ändern von Dokumenten betrifft: Kommentare, Formulare und der Rückgängig-Verlauf.

## Rückgängig-Verlauf {#undo-history}

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Maximale Rückgängig-Schritte](/settings/editing#maximum-undo-steps) | Wie viele Änderungen eines Dokuments **Rückgängig** zurücknehmen kann (0–1000) | 100 |
| [Maximale Wiederholen-Schritte](/settings/editing#maximum-redo-steps) | Wie viele zurückgenommene Änderungen **Wiederholen** zurückholen kann (0–1000) | 100 |

Jedes offene Dokument hat seinen eigenen Verlauf. **0** schaltet «Rückgängig» oder «Wiederholen» aus. Ist die Grenze erreicht, wird der älteste Schritt vergessen. Eine neue Grenze gilt für ein Dokument ab der nächsten Änderung oder dem nächsten «Rückgängig».

Die Schritte teilen sich alles, was eine Änderung nicht berührt hat. Darum braucht ein Schritt meist wenig Speicher – etwa so viel wie die geänderten Teile des Dokuments. Die Schritte eines Dokuments belegen nie mehr als 512 MB; darüber werden ebenfalls die ältesten Schritte vergessen.

> [!NOTE] Eine vergessene gespeicherte Fassung
> Ist die gespeicherte Fassung nicht mehr im Verlauf, kann «Rückgängig» nicht zu ihr zurückkehren. Das Dokument gilt dann als geändert, auch nach «Rückgängig», bis es neu gespeichert wird.

## Autor {#author-identity}

Jede neue Notiz, jede Markierung und jeder andere Kommentar trägt den Namen des Autors. Der Name wird im Dokument gespeichert. Wer das Dokument öffnet, sieht ihn also.

| Einstellung | Auswahl | Standard |
| --- | --- | --- |
| [Autor neuer Kommentare](/settings/editing#author-of-new-annotations) | Anonym (Benutzernamen nicht preisgeben), Systembenutzername, Eigener Name | Anonym |
| [Benutzerdefinierter Autorenname](/settings/editing#custom-author-name) | Der eigene Name, verwendet bei der Wahl «Eigener Name» | Leer |

- **Anonym** schreibt *Unbekannt* als Autor.
- **Systembenutzername** schreibt den Namen, mit dem die Person am Computer angemeldet ist.
- **Eigener Name** schreibt den Namen, der bei **Benutzerdefinierter Autorenname** steht. Ist das Feld leer, wird *Unbekannt* geschrieben. Unsichtbare Zeichen, die einen Namen verfälschen könnten, werden entfernt.

Die Einstellung betrifft nur neue Kommentare; die Autoren vorhandener Kommentare ändern sich nicht.

## Formulare {#forms}

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Formularfelder hervorheben](/settings/editing#highlight-form-fields) | Färbt alle ausfüllbaren Felder ein, damit sie auf einen Blick zu finden sind | Ein |
| [Erforderliche Formularfelder hervorheben](/settings/editing#highlight-required-form-fields) | Zeigt die Felder, die ausgefüllt werden müssen, in einer eigenen Farbe | Ein |
| [Bearbeiten schreibgeschützter Felder erlauben](/settings/editing#allow-editing-of-read-only-fields) | Erlaubt das Ändern von Feldern, die das Formular als schreibgeschützt kennzeichnet | Aus |

**Bearbeiten schreibgeschützter Felder erlauben** nur einschalten, wenn ein Formular ein Feld sperrt, das ausgefüllt werden muss – zum Beispiel, wenn ein Skript des Formulars das Feld freigeben würde, denn PDF4QT führt die Skripte von Formularen nicht aus. Ein gesperrtes Dokument, ein Dokument, das das Ausfüllen nicht erlaubt, und ein XFA-Formular bleiben auch mit dieser Einstellung schreibgeschützt. Siehe [Formulare ausfüllen](/help/forms).

## Kommentare {#annotations}

[Markierleiste bei ausgewähltem Text zeigen](/settings/editing#show-markup-bar-when-text-is-selected) (am Anfang eingeschaltet) zeigt über ausgewähltem Text eine kleine Leiste mit **Markierung**, **Unterstreichung**, **Durchstreichen**, **Gewellt**, **Markieren und kommentieren** und **Kopieren**. Ausschalten, falls die Leiste stört; die Markierungen bleiben im Bereich «Kommentieren» und über ihre Tastenkürzel erreichbar. Siehe [Ein Dokument kommentieren](/help/annotations).
