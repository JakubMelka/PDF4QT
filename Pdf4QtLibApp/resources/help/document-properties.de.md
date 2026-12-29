---
title: Dokumenteigenschaften, Links und Darstellungsprobleme
category: open-and-view
order: 60
summary: Die Eigenschaften eines Dokuments, wie Links und Aktionen eines Dokuments geöffnet werden, Darstellungsprobleme und die Entwickleransicht.
keywords: eigenschaften, informationen, titel, autor, thema, stichwörter, benutzerdefinierte eigenschaften, metadaten, XMP, titel ändern, autor ändern, papierformat, seitengrösse, dateigrösse, PDF-version, schriften, schriftarten, eingebettet, sicherheit, verschlüsselung, berechtigungen, passwort, besitzerpasswort, eingeschränkt, drucken geht nicht, kopieren geht nicht, entsperren, anzeigeeinstellungen, druckeinstellungen, link, weblink, URL, programm, starten, JavaScript, skript, formular, darstellungsprobleme, fehler, entwickler, textblöcke, zeichenzeiten, properties, information, title, author, subject, keywords, custom properties, metadata, XMP, change title, change author, paper size, page size, file size, PDF version, fonts, embedded, security, encryption, permissions, password, owner password, restricted, cannot print, cannot copy, unlock, viewer preferences, print settings, link, web link, URL, program, launch, JavaScript, script, form, rendering issues, errors, developer, text blocks, render times
related: /help/read-documents, /help/signatures, /help/settings-security, /settings/security
---
Die Eigenschaften beschreiben das Dokument selbst und die Datei auf der Festplatte. Öffnen lassen sie sich mit **Datei › Eigenschaften…** oder mit **Ctrl+D**. Sie erscheinen im Tab anstelle des Dokuments; **Zurück zum Dokument** oben führt wieder zu den Seiten.

## Abschnitte {#sections}

In der Liste links auf einen Abschnitt klicken:

| Abschnitt | Was er zeigt |
| --- | --- |
| Eigenschaften | Titel, Thema, Autor und Stichwörter des Dokuments, das Programm, mit dem es erstellt wurde, die PDF-Version, die Daten, die Anzahl Seiten und ihr Papierformat, Name, Ordner und Grösse der Datei sowie die benutzerdefinierten Eigenschaften des Autors |
| Sicherheit | Die Verschlüsselung des Dokuments und was damit erlaubt ist (drucken, kopieren, Seiten ändern, Formulare ausfüllen) |
| Schriftarten | Die Schriften auf den Seiten und ob sie im Dokument eingebettet sind. Eine Schrift, die *Nicht eingebettet* ist, kann auf einem anderen Computer anders aussehen |
| Anzeige und Druck | Wie das Dokument nach Wunsch des Autors angezeigt und gedruckt werden soll |
| XMP-Metadaten | Die Metadaten des Dokuments als XML, für Fachleute |

**Alles kopieren** kopiert die Eigenschaften aller Abschnitte als Text; der Kopierknopf einer Zeile kopiert ihren Wert.

## Eigenschaften ändern {#change-the-properties}

Titel, Thema, Autor, Stichwörter und die benutzerdefinierten Eigenschaften lassen sich ändern:

1. Am Ende der Zeile auf den Stift (**Bearbeiten**) klicken.
2. Den neuen Wert eintippen und **Enter** drücken. **Esc** bricht die Änderung ab.
3. **Ctrl+S** drücken, um das Dokument zu speichern.

Jede Änderung ist ein Schritt für **Rückgängig**. Die anderen Zeilen, zum Beispiel die Daten und das Programm, lassen sich nicht ändern, und eine neue benutzerdefinierte Eigenschaft lässt sich hier nicht hinzufügen. Um die Metadaten vor dem Weitergeben aus einem Dokument zu entfernen, gibt es [Versteckte Daten entfernen](/help/tool-protect-sanitize).

Im Abschnitt **XMP-Metadaten** das XML bearbeiten und auf **Änderungen anwenden** klicken, oder auf **Verwerfen**, um zu den Metadaten des Dokuments zurückzukehren. Hat das XML einen Fehler, nennt der Text darunter die Zeile, und nichts wird geändert. **Standard-Metadaten erstellen** erzeugt die XMP-Metadaten aus den Eigenschaften eines Dokuments, das noch keine hat.

> [!NOTE] Gesperrte Dokumente
> Ein gesperrtes Dokument lässt sich nicht ändern, und seine Zeilen haben keinen Stift. Zuerst entsperren oder **Kopie bearbeiten** verwenden.

## Eingeschränkte Dokumente und das Besitzerpasswort {#restricted-documents-and-the-owner-password}

Der Autor eines verschlüsselten Dokuments kann einschränken, was damit erlaubt ist: drucken, Text und Bilder kopieren, kommentieren, Formulare ausfüllen, Seiten einfügen, drehen und entfernen oder andere Änderungen. Ein solches Dokument öffnet sich ohne Frage, und PDF4QT hält sich an die Einschränkungen – auch bei einem KI-Assistenten. **Berechtigungen** im Abschnitt **Sicherheit** listet auf, was das Dokument erlaubt.

Beim Start einer Aktion, die das Dokument nicht erlaubt, nennt PDF4QT die fehlende Berechtigung und fragt nach dem **Besitzerpasswort** des Dokuments. Für Besitzer des Dokuments:

1. Das Besitzerpasswort eintippen und auf **Entsperren** klicken. Die Einschränkungen sind aufgehoben, bis der Tab geschlossen wird.
2. Die Aktion nochmals starten (ein Werkzeug macht von selbst weiter).

**Mit Besitzerpasswort entsperren…** im Abschnitt **Sicherheit** macht dasselbe ohne Aktion. Das Passwort wird nicht gespeichert; eine gespeicherte Datei behält die Verschlüsselung und ihre Einschränkungen und ist deshalb beim nächsten Öffnen wieder eingeschränkt. Um die Einschränkungen dauerhaft zu entfernen, gibt es [Passwort entfernen](/help/tool-protect-unlock).

Ist das Besitzerpasswort nicht bekannt, den Autor des Dokuments danach fragen. Das Passwort zum Öffnen des Dokuments ist meistens ein anderes. Es gibt keine Einstellung, um die Einschränkungen eines Dokuments zu ignorieren.

Ein für Zertifikate verschlüsseltes Dokument hat kein Besitzerpasswort: Seine Berechtigungen kommen vom Zertifikat, mit dem es geöffnet wurde, und kein Passwort kann sie ändern.

## Links und Aktionen {#links-and-actions}

Ein Link im Dokument zeigt sein Ziel, wenn der Mauszeiger darauf steht: Die Adresse erscheint in einem Hinweis und in der Statusleiste.

- **Ein Link im Dokument** führt sofort zu seiner Seite.
- **Ein Weblink** (http, https oder eine E-Mail-Adresse) fragt jedes Mal nach – *Weblink öffnen?* oder *E-Mail-Link öffnen?* –, bevor er sich im Webbrowser oder im E-Mail-Programm öffnet. Die Adresse prüfen – ein Link in einem Dokument kann auf eine gefälschte Website führen. Auf **Link öffnen** klicken, um ihn zu öffnen; **Link kopieren** kopiert stattdessen die Adresse. Andere Arten von Adressen werden nie geöffnet. **Öffnen von Weblinks erlauben** unter [Einstellungen › Sicherheit](/settings/security#allow-uri-link-launch) schaltet Weblinks aus (standardmässig eingeschaltet).
- **Ein Link auf ein anderes PDF-Dokument** öffnet es in einem neuen Tab.
- **Ein Link auf eine Datei auf einem anderen Computer** (eine Netzwerkfreigabe) wird durch einen Klick nicht geöffnet, weil dabei eine Verbindung zu diesem Computer entsteht. Die Leiste über der Seite weist darauf hin; **Trotzdem öffnen** öffnet ihn.
- **Ein Programm oder eine Datei**, die ein Dokument starten will, startet nie ohne Bestätigung (*Programm aus … starten?*, *Datei aus … öffnen?*), und nur wenn **Starten von Programmen erlauben** unter [Einstellungen › Sicherheit](/settings/security#allow-application-launch) es zulässt (standardmässig ausgeschaltet).

Wird ein Link nicht geöffnet, nennt eine Leiste über der Seite den Grund. **Sicherheitseinstellungen** öffnet die Einstellung, die Weblinks oder Programme ein- und ausschaltet. Siehe [Sicherheitseinstellungen](/help/settings-security).

Um einen Link auszuwählen oder zu bearbeiten, statt ihm zu folgen, mit **Ctrl** (**Command** auf macOS) darauf klicken; in einem Dokument, das sich ändern lässt, steht das auch im Hinweis zum Link. Um die Links zu entfernen, die aus dem Dokument hinausführen, gibt es [Externe Links entfernen](/help/tool-protect-remove-links).

> [!WARNING] Skripte und Formulare
> PDF4QT führt kein JavaScript aus Dokumenten aus. Ein Formular, das seine Felder mit Skripten berechnet oder prüft, funktioniert ohne sie, und eine Leiste weist darauf hin: Die berechneten Felder von Hand ausfüllen. Ein Formular wird nie ins Internet gesendet; es speichern und die Datei per E-Mail senden.

## Darstellungsprobleme {#rendering-issues}

Lässt sich ein Teil einer Seite nicht genau zeichnen (eine nicht eingebettete Schrift, ein nicht unterstützter Verlauf, ein beschädigter Inhalt), zeigt die Statusleiste die Anzahl der Probleme. Darauf klicken oder **Ctrl+E** drücken, um die Liste zu sehen; ein Klick auf ein Problem zeigt seine Seite. Geprüft werden nur die Seiten, die schon angezeigt wurden.

Die Probleme ändern das Dokument nicht. Fehlt auf einer Seite etwas Wichtiges, am besten beim Autor eine neue Kopie der Datei verlangen; zeigen andere Programme sie richtig an, lässt sich das mit **Problem melden** auf der Seite [Support](/support) melden.

## Entwickleransicht {#developer-view}

Mit dem **Entwicklermodus** unter [Einstellungen › Erweitert](/settings/advanced#developer-mode) können die Seiten die Blöcke (**Textblöcke anzeigen**) und die Zeilen (**Textzeilen anzeigen**) des erkannten Textes zeigen sowie die Zeit für das Kompilieren und Zeichnen jeder Seite (**Zeigt die Kompilierungs-/Zeichnungszeit der Seite an**). Das hilft herauszufinden, warum ein Text in falscher Reihenfolge ausgewählt oder vorgelesen wird. Siehe [Erweiterte Einstellungen](/help/settings-advanced).
