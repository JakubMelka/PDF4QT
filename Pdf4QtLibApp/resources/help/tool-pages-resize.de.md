---
title: Seitengrösse ändern
category: tools
order: 24
summary: Seiten auf ein anderes Papierformat bringen oder Ränder hinzufügen.
keywords: grösse ändern, seitengrösse, papierformat, papiergrösse, format ändern, skalieren, vergrössern, verkleinern, an seite anpassen, ränder, ränder hinzufügen, binderand, heftrand, anker, ausrichtung, gleiche grösse für alle seiten, resize, page size, paper size, change format, scale, enlarge, shrink, fit to page, margins, add margins, binding margin, anchor, a5, a4, a3, letter, legal, orientation, same size for all pages
related: /tools/pages.resize, /tools/pages.crop, /help/tools
---
«Seitengrösse ändern» bringt Seiten auf ein anderes Papierformat, zum Beispiel Letter-Seiten auf A4, gibt allen Seiten eines gemischten Dokuments die gleiche Grösse oder fügt Ränder hinzu. Der Inhalt wird passend skaliert, oder er behält seine Grösse. Um die Kanten von Seiten abzuschneiden, [Seiten zuschneiden](/help/tool-pages-crop) verwenden; um die Datei kleiner zu machen, [Verkleinern](/help/tool-optimize-compress).

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Seitengrösse ändern** wählen. Oder **Ctrl+K** drücken, *seitengrösse ändern* tippen und auf der Seite des Werkzeugs das Dokument wählen. In der Mitte ist eine Seite zu sehen, wie sie ist (**Jetzt**) und wie sie wird (**Nachher**); die gestrichelte Linie zeigt die Fläche innerhalb der Ränder.
2. Links **Seiten für die Grössenänderung** prüfen. Das Werkzeug startet mit **Alle** Seiten, oder mit den unter **Miniaturen** ausgewählten Seiten, wenn dort zwei oder mehr ausgewählt sind. Um nur die angezeigte Seite zu ändern, auf **Aktuelle** klicken (siehe [Seiten wählen](/help/tools#choose-pages)).
3. In der Symbolleiste bei **Grösse** das neue Papier wählen, zum Beispiel **A4**.
4. Soll der Inhalt weisse Ränder erhalten, diese rechts bei **Ränder** eintippen.
5. Links andere Miniaturen anklicken, um diese Seiten vorher und nachher zu prüfen. Ein Klick dort zeigt nur die Seite; er ändert nicht, welche Seiten angepasst werden.
6. Rechts die **Zusammenfassung** prüfen und auf **Grösse von … Seiten ändern** klicken (oder **Ctrl+Enter** drücken). Bis hierhin ist das Dokument unverändert.
7. Wählen, was mit dem Ergebnis geschehen soll: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Nach **In diesem Tab behalten** das Dokument mit **Ctrl+S** speichern.

### Die Einstellungen {#the-settings}

In der Symbolleiste:

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| **Grösse** | Das neue Papier: **A5**, **A4**, **A3**, **Letter**, **Legal** oder **Benutzerdefiniert**. **Seitengrösse beibehalten** ändert nur die Ränder und die Lage des Inhalts | A4 |
| **Ausrichtung** | **Auto**: Eine Seite im Querformat erhält Papier im Querformat. **Hochformat** und **Querformat** geben jeder Seite das gleiche Papier. Nur bei einem Format mit Namen | Auto |
| **Inhalt** | **Einpassen** vergrössert oder verkleinert den Inhalt, bis er die Fläche innerhalb der Ränder füllt. **Grösse beibehalten** lässt ihn so gross, wie er ist; was nicht auf das Papier passt, wird ausgeblendet, nicht gelöscht | Einpassen |
| **Anker** | Wo der Inhalt liegt, wenn die Fläche grösser oder kleiner ist als er: eine von neun Stellen | Mitte mittig |

Im Bereich rechts:

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| **Breite**, **Höhe** | Das Papier bei der Grösse **Benutzerdefiniert** | 210 × 297 mm |
| **Ränder**: **Links**, **Oben**, **Rechts**, **Unten** | Weisse Ränder um den Inhalt | 0 mm |
| **Versatz X** | Verschiebt den Inhalt nach rechts, ein negativer Wert nach links | 0 mm |
| **Versatz Y** | Verschiebt den Inhalt nach unten, ein negativer Wert nach oben | 0 mm |
| **Seitenverhältnis beibehalten** | Der Inhalt behält seine Proportionen. Ausgeschaltet wird er über die ganze Fläche gestreckt | ein |
| **Kommentare und Formularfelder skalieren** | Kommentare und Formularfelder werden mit dem Inhalt skaliert. Ausgeschaltet werden sie nur mit ihm verschoben | ein |

Die letzten zwei gelten nur bei **Einpassen**.

### Häufige Aufgaben {#frequent-tasks}

| Aufgabe | Einstellungen |
| --- | --- |
| Ein amerikanisches Dokument auf A4 drucken | **Grösse: A4**, **Inhalt: Einpassen** |
| Allen Seiten die gleiche Grösse geben | **Alle** Seiten, **Grösse: A4**, **Ausrichtung: Hochformat** (mit **Auto** bleiben Seiten im Querformat quer) |
| Einen Rand zum Binden hinzufügen | **Grösse: Seitengrösse beibehalten**, **Inhalt: Einpassen**, **Links** 15 mm |
| Weissen Platz für Notizen schaffen, ohne den Text zu verkleinern | **Grösse: Benutzerdefiniert** mit grösserer **Breite**, **Inhalt: Grösse beibehalten**, **Anker: Mitte links** |

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die sichtbare Fläche jeder Seite wird auf das neue Papier gesetzt. Was vorher weggeschnitten war, bleibt ausgeblendet.
- Bei **Einpassen** wandert alles mit dem Inhalt mit, was zu einer Stelle auf der Seite gehört: Links und Lesezeichen, Kommentare, Formularfelder und die Tags für die Barrierefreiheit. Eine Messung zeigt weiterhin die gleiche wirkliche Distanz.
- Bei **Grösse beibehalten** wird auf den Seiten nichts neu geschrieben. Nur ihre Grösse ändert sich, sie lässt sich also später wieder zurückstellen.
- Ein signiertes Dokument bleibt signiert: Die Änderung wird nach dem signierten Teil der Datei gespeichert. Ein zertifiziertes Dokument kann nur als Kopie ohne seine Signaturen gespeichert werden, siehe [Wenn nur eine Kopie gespeichert werden kann](/help/tools#when-only-a-copy-can-be-saved).

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Anzeige | Was tun |
| --- | --- |
| *Ränder überschreiten die Seitengrösse* | Die Ränder lassen keinen Platz für den Inhalt; der Text sagt, welche es sind und auf welcher Seite. Kleinere Ränder eintippen oder eine grössere Grösse wählen |
| **Seitengrösse ändern** ist grau | Es ist keine Seite ausgewählt, oder die Ränder passen nicht |
| *Die Seiten haben diese Grösse bereits.* | Es gibt nichts zu ändern |
| *Die Berechtigungen des Dokuments erlauben kein Verschieben der Kommentare und Formularfelder* | **Inhalt: Grösse beibehalten** wählen, oder das Dokument mit dem Besitzerpasswort öffnen |
| **Besitzerpasswort für …** | Der Autor erlaubt keine Änderungen am Dokument. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
