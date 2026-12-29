---
title: Externe Links entfernen
category: tools
order: 40
summary: Links entfernen, die aus dem Dokument hinausführen.
keywords: links, weblinks, webadresse, e-mail-adresse, links entfernen, links löschen, links deaktivieren, extern, url, hyperlinks, verknüpfungen, mailto, phishing, nicht anklickbar, links, web links, web address, e-mail address, remove links, delete links, disable links, external, url, hyperlinks, mailto, phishing, not clickable
related: /tools/protect.remove-links, /tools/protect.sanitize, /help/tools
---
«Externe Links entfernen» entfernt die Links, die aus dem Dokument hinausführen: zu Webseiten, E-Mail-Adressen und anderen Adressen. Das ist nützlich, wenn ein Dokument seine Leser nirgendwohin schicken soll, zum Beispiel weil es die Webseiten nicht mehr gibt oder weil sie nicht vertrauenswürdig sind.

Nur der Link verschwindet. Der Text oder das Bild darunter bleibt auf der Seite, lässt sich aber nicht mehr anklicken. Links, die innerhalb des Dokuments springen, zum Beispiel vom Inhaltsverzeichnis aus, funktionieren weiterhin.

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in seiner Symbolleiste auf **Werkzeuge** klicken und **Externe Links entfernen** wählen. Oder **Ctrl+K** drücken, *externe links entfernen* eintippen und das Dokument auf der Seite des Werkzeugs wählen.
2. Der Bereich **Externe Links** links listet alle nach Seiten auf, mit der Adresse, zu der sie führen. Alle sind angehakt, es werden also alle entfernt.
3. Die Häkchen der Links entfernen, die bleiben sollen. Auf eine Zeile klicken, um den Link auf seiner Seite zu sehen.
4. Auf **… Links entfernen** klicken (oder **Ctrl+Enter** drücken); der Knopf sagt, wie viele Links verschwinden.
5. Wählen, was mit dem Ergebnis geschieht. **In diesem Tab behalten** ist empfohlen; das Dokument muss danach noch mit **Speichern** gesichert werden. Der Name einer Kopie endet mit *_no_links*.

### Mit einer langen Liste arbeiten {#work-with-a-long-list}

- **Einblenden** in der Symbolleiste listet **Alle Links** auf, nur **Webadressen** (http und https) oder nur **E-Mail-Adressen**. Links zu anderen Adressen, zum Beispiel ftp, stehen nur unter **Alle Links**.
- **Alles auswählen** und **Nichts auswählen** setzen oder entfernen die Häkchen der Links, die gerade in der Liste stehen.

> [!IMPORTANT] «Einblenden» begrenzt nicht, was entfernt wird
> Ein angehakter Link wird auch entfernt, wenn ihn die Liste nicht zeigt. Um nur die E-Mail-Adressen zu entfernen: bei **Alle Links** auf **Nichts auswählen** klicken, **E-Mail-Adressen** wählen und auf **Alles auswählen** klicken.

### Was das Werkzeug nicht entfernt {#what-the-tool-does-not-remove}

- Die Adresse, die im Text steht. Manche PDF-Programme machen aus einem solchen Text von selbst einen Link. Um den Text zu entfernen, gibt es [Inhalt schwärzen](/help/tool-protect-redact).
- Links auf andere Dateien, Links in den Lesezeichen und Knöpfe von Formularen.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Sonst ändert sich im Dokument nichts.
- Ein signiertes Dokument lässt sich mit seinen Signaturen speichern: Die Änderung wird danach angefügt. Die Signaturen bleiben für die signierte Version gültig, und diese Version, **mit den Links**, bleibt in der Datei. Um die Links ganz loszuwerden, eine Kopie speichern und darauf [Versteckte Daten entfernen](/help/tool-protect-sanitize) ausführen; die Signaturen dieser Kopie sind dann ungültig.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was erscheint | Was zu tun ist |
| --- | --- |
| **Keine externen Links** | Das Dokument hat keine. Eine Adresse, die sich in einem anderen Programm anklicken lässt, ist vielleicht nur Text, aus dem dieses Programm einen Link macht |
| Der Knopf ist grau | Kein Link ist angehakt |
| **Besitzerpasswort für …** | Der Autor erlaubt keine Änderungen. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |

### Befehlszeile {#command-line}

PdfTool entfernt alle externen Links eines Dokuments. **Dabei wird die Eingabedatei überschrieben**, deshalb vorher eine Kopie davon anlegen:

```
pdftool remove-external-links input.pdf
```
