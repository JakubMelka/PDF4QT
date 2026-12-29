---
title: Formulare ausfüllen
category: edit-content
order: 30
summary: Die Felder eines PDF-Formulars ausfüllen, Änderungen rückgängig machen und das ausgefüllte Dokument speichern.
keywords: formular, feld, ausfüllen, ausfüllbar, formular ergänzen, kontrollkästchen, häkchen, optionsfeld, textfeld, auswahl, liste, tabulator, zurücksetzen, rückgängig, berechnet, schreibgeschützt, speichern, form, field, fill, fill in, fill out, fillable, complete a form, check box, tick, radio button, text field, choice, list, tab, reset, undo, calculated, xfa, read only, save
related: /help/annotations, /help/tool-protect-sign-by-hand, /help/signatures, /settings/editing#highlight-form-fields
---
Ein PDF-Formular hat Felder, die sich direkt auf der Seite ausfüllen lassen: Textfelder, Kontrollkästchen, Optionsfelder und Auswahllisten. Es braucht kein Werkzeug, einfach das Dokument öffnen. PDF4QT färbt die Felder ein, damit zu sehen ist, wo geschrieben werden kann.

## Formular ausfüllen {#fill-in-a-form}

1. Das Dokument mit dem Formular öffnen.
2. Auf ein Feld klicken und den Wert eintippen oder einen Wert aus der Liste wählen. Kontrollkästchen und Optionsfelder ändern sich mit einem Klick oder mit der **Leertaste**.
3. **Enter** bestätigt ein Textfeld, **Esc** stellt den vorherigen Wert wieder her. Ein Feld wird auch mit einem Klick an eine andere Stelle bestätigt.
4. **Tab** geht zum nächsten Feld und **Shift+Tab** zum vorherigen, Seite für Seite in der Reihenfolge der Felder jeder Seite; die Seite rollt zum Feld. Nach dem letzten Feld geht **Tab** zum nächsten Teil des Fensters.
5. Das Dokument mit **Speichern** speichern, oder eine ausgefüllte Kopie mit **Speichern unter**.

Jedes bestätigte Feld ist ein Schritt, den **Rückgängig** (Ctrl+Z) zurücknimmt. Wird in einem Feld gerade getippt, bestätigt **Rückgängig** zuerst das Feld und nimmt dann den Schritt zurück – **Wiederholen** bringt den Text zurück. **Speichern** und das Schliessen des Dokuments bestätigen das Feld, in dem gerade getippt wird. So geht nichts Eingetipptes verloren.

Ein Formular kann einen Knopf zum Zurücksetzen haben. Er stellt die Felder in einem Schritt *Formular zurücksetzen* auf ihre Standardwerte zurück; **Rückgängig** bringt die eigenen Werte wieder.

## Formular ohne Felder {#a-form-without-fields}

Viele Formulare sind nur eine gedruckte Seite mit Linien und Rahmen: Nichts ist eingefärbt, und ein Klick bewirkt nichts. Auch sie lassen sich ausfüllen:

- **Einfügen › Textfeld** in der Symbolleiste schreibt einen Text an eine beliebige Stelle der Seite, siehe [Dokument kommentieren](/help/annotations#insert-a-note-a-text-box-a-shape-or-a-stamp).
- [Von Hand unterschreiben](/help/tool-protect-sign-by-hand) fügt einen Text, ein Häkchen, ein Kreuz oder die eigene Unterschrift hinzu.

## Formular unterschreiben {#sign-a-form}

Ein Feld für eine Signatur wird nicht durch Tippen ausgefüllt. Für eine digitale Signatur im Feld [Mit Zertifikat signieren](/help/tool-protect-sign) verwenden, für das Bild der eigenen Unterschrift [Von Hand unterschreiben](/help/tool-protect-sign-by-hand). Erst ganz am Schluss unterschreiben, wenn alle anderen Felder ausgefüllt sind.

## Felder, die sich nicht ausfüllen lassen {#fields-that-cannot-be-filled}

- Ein **gesperrtes** Dokument kann nicht geändert werden – im Tab auf das Schloss klicken und **Entsperren** wählen.
- Erlaubt der Autor des Dokuments das Ausfüllen nicht, reagieren die Felder nicht. Hat das Dokument ein Besitzerpasswort, bietet die Leiste *Dieses Formular kann nicht ausgefüllt werden* über der Seite **Mit Besitzerpasswort entsperren** an. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it).
- **Schreibgeschützte Felder** behalten ihre Werte. Das Bearbeiten lässt sich unter [Einstellungen › Bearbeiten](/settings/editing#allow-editing-of-read-only-fields) erlauben.
- **XFA-Formulare** werden angezeigt, aber PDF4QT kann sie nicht ausfüllen; eine Leiste über der Seite weist darauf hin. Siehe [XFA-Formulare](#xfa-forms).

## XFA-Formulare {#xfa-forms}

Ein XFA-Formular beschreibt seine Seiten selbst. PDF4QT zeichnet das Formular und zeigt es mit den Seiten seines Layouts – auch wenn das Layout mehr Seiten oder Seiten in anderen Grössen hat als die PDF-Datei. Die Felder lassen sich nicht ausfüllen, und PDF4QT führt die Skripte des Formulars nicht aus.

Weichen die Seiten des Layouts von den Seiten der Datei ab, wird das Dokument nur zum Lesen angezeigt:

- Kommentare, Hinweise, die Gliederung, die Seiten und die Eigenschaften des Dokuments können nicht geändert werden, auch nicht von Assistenten. Die Leiste über der Seite weist darauf hin.
- Das Öffnen verändert das Dokument nicht, es hat also keine ungespeicherten Änderungen. **Speichern unter** schreibt die Originaldatei unverändert, und **E-Mail** hängt die Originaldatei an.
- Miniaturen, Navigation, Seitenzahlen und Drucken verwenden die Seiten des Layouts. Das Formular selbst wird auf den Seiten der Dokumentansicht gezeichnet; die Miniaturen und die gedruckten Seiten zeigen den Inhalt der PDF-Seiten in der Grösse der Layoutseiten.
- Der Text des Formulars wird vom Formular gezeichnet, nicht von den Seiten der Datei. Die Suche findet deshalb nur Text, der in den Seiten der Datei steht.

## Berechnete Felder {#calculated-fields}

Manche Formulare berechnen Felder mit Skripten, zum Beispiel die Summe anderer Felder. PDF4QT führt keine Skripte aus. Diese Felder sind deshalb entsperrt, und eine Leiste über der Seite fordert dazu auf, die Werte von Hand einzutragen.

## Optionen {#options}

[Formularfelder hervorheben](/settings/editing#highlight-form-fields) färbt alle Felder ein, die sich ausfüllen lassen, und [Erforderliche Formularfelder hervorheben](/settings/editing#highlight-required-form-fields) kennzeichnet die Felder, die ausgefüllt werden müssen. Beides ist standardmässig eingeschaltet. Eine Änderung der Einstellungen gilt sofort für die geöffneten Dokumente. Siehe [Einstellungen zum Bearbeiten](/help/settings-editing).

> [!WARNING] Signierte Dokumente
> Das Ausfüllen eines Formulars verändert das Dokument. Ist das Dokument signiert, fragt PDF4QT vor dem Speichern nach und speichert die Änderungen als Update nach dem signierten Teil der Datei. So bleibt die Signatur für ihre Version gültig. Die Änderung nach der Signatur ist bei den Signaturen des Dokuments zu sehen.
