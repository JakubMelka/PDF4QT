---
title: Rechte einschränken
category: tools
order: 52
summary: Drucken, Kopieren und Bearbeiten des Dokuments einschränken.
keywords: berechtigungen, rechte, einschränken, besitzerpasswort, drucken verhindern, drucken sperren, kopieren verhindern, kopieren sperren, nicht bearbeiten, schreibgeschützt, nur formulare ausfüllen, einschränkungen ändern, einschränkungen entfernen, verschlüsselung, drm, permissions, restrict, owner password, prevent printing, disable printing, prevent copying, disable copying, no editing, read only, allow only filling in forms, rights, change restrictions, remove restrictions, encryption, drm
related: /tools/protect.permissions, /tools/protect.password, /tools/protect.unlock, /help/tools
---
Mit «Rechte einschränken» können alle das Dokument lesen, aber nur begrenzt etwas damit machen: es drucken, daraus kopieren, es ändern, seine Formulare ausfüllen. Ein selbst gewähltes Besitzerpasswort hebt die Grenzen auf.

> [!WARNING] Das hält ein Dokument nicht geheim
> Ohne Passwort zum Öffnen können alle das Dokument lesen. Die Einschränkungen sind eine Bitte, an die sich PDF-Programme halten; auch PDF4QT hält sich daran und bietet keinen Weg darum herum. Ein Programm, das sie ignoriert, kann trotzdem drucken oder kopieren. Für vertraulichen Inhalt [Mit Passwort schützen](/help/tool-protect-password) verwenden oder in diesem Werkzeug **Auch zum Öffnen ein Passwort verlangen** anhaken.

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in seiner Symbolleiste auf **Werkzeuge** klicken und **Rechte einschränken** wählen. Oder **Ctrl+K** drücken, *rechte einschränken* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. In der Mitte anhaken, was beim Lesen erlaubt ist. Alles, was nicht angehakt ist, braucht das Besitzerpasswort. Schnell geht es mit dem Knopf **Vorgabe** in der Symbolleiste, siehe [Vorgaben](#presets).
3. Links das **Besitzerpasswort** tippen und wiederholen. Es ist zwingend.
4. Soll auch beim Öffnen des Dokuments ein Passwort nötig sein, **Auch zum Öffnen ein Passwort verlangen** anhaken und das Passwort zum Öffnen zweimal tippen. Es muss anders sein als das Besitzerpasswort, sonst könnten alle Leser die Einschränkungen aufheben.
5. Rechts den Bereich **Nach dem Anwenden** ansehen: Er fasst zusammen, was beim Lesen möglich ist und ob ein Passwort zum Öffnen nötig ist.
6. Auf **Einschränkungen anwenden** klicken (oder **Ctrl+Enter** drücken).
7. Wählen, was mit dem Ergebnis geschehen soll. Empfohlen ist **Als Kopie speichern**; der Name der Kopie endet mit *_restricted*. Die Originaldatei bleibt ohne Einschränkungen, also nicht aus Versehen diese verschicken.

> [!WARNING] Hat das Dokument schon ein Passwort zum Öffnen?
> Dieses Werkzeug ersetzt den ganzen Schutz. Darum ist **Auch zum Öffnen ein Passwort verlangen** bei einem solchen Dokument angehakt; das Passwort zum Öffnen erneut tippen. Wird das Häkchen entfernt, **öffnet sich das Ergebnis ohne Passwort**, und das Werkzeug warnt davor.

### Was sich erlauben lässt {#what-you-can-allow}

| Berechtigung | Was sie erlaubt |
| --- | --- |
| **In niedriger Auflösung drucken** | Drucken in Entwurfsqualität |
| **In hoher Auflösung drucken** | Drucken in voller Qualität. Hakt auch die niedrige Auflösung an |
| **Dokumentinhalte ändern** | Text, Bilder und anderen Inhalt der Seiten bearbeiten |
| **Dokument zusammenstellen** | Seiten einfügen, drehen und löschen und die Lesezeichen bearbeiten, auch wenn das Ändern der Inhalte nicht erlaubt ist |
| **Kommentare und Formularfelder bearbeiten** | Kommentare und andere Anmerkungen hinzufügen und ändern. Das Ausfüllen von Formularen ist enthalten, darum ist **Formulare ausfüllen** dann angehakt und grau |
| **Formulare ausfüllen** | Bestehende Formularfelder ausfüllen und darin signieren |
| **Inhalt kopieren und extrahieren** | Text und Bilder in andere Anwendungen kopieren |
| **Zugriff für Screenreader** | Immer erlaubt. Programme, die Dokumente für Menschen mit Sehbehinderung vorlesen, müssen immer funktionieren |

### Vorgaben {#presets}

Eine Vorgabe setzt nur die Häkchen in der Liste, danach lässt sich alles noch ändern; der Knopf zeigt dann **Vorgabe: Benutzerdefiniert**.

| Vorgabe | Was beim Lesen möglich ist |
| --- | --- |
| **Nur anzeigen** | Nur lesen |
| **Anzeigen und drucken** | Lesen und drucken. Damit beginnt das Werkzeug beim ersten Mal |
| **Drucken und Formulare ausfüllen** | Lesen, drucken und die Formularfelder ausfüllen |
| **Alles erlauben** | Alles. Nur der Schutz selbst braucht das Besitzerpasswort |

### Einstellungen {#settings}

**Algorithmus** und **Verschlüsseln** in der Symbolleiste sind gleich wie bei [Mit Passwort schützen](/help/tool-protect-password#settings). **AES 256 Bit** und **Alles** beibehalten, ausser der Empfänger hat ein sehr altes PDF-Programm. PDF4QT merkt sich die zuletzt verwendeten Berechtigungen und Einstellungen, aber nie ein Passwort.

### Die Einschränkungen später ändern oder entfernen {#change-or-remove-the-restrictions-later}

- Zum Ändern «Rechte einschränken» beim eingeschränkten Dokument öffnen. Der Dialog **Besitzerpasswort erforderlich** fragt nach dem Besitzerpasswort. Die Liste beginnt mit den Berechtigungen dieses Dokuments. Das Nötige ändern und wieder ein Besitzerpasswort tippen.
- Zum endgültigen Entfernen [Passwort entfernen](/help/tool-protect-unlock) verwenden.
- Ist nur jetzt gerade eine verbotene Aktion nötig, zum Beispiel Drucken, das Dokument nicht ändern: PDF4QT fragt nach dem Besitzerpasswort und erlaubt die Aktion, bis das Dokument geschlossen wird.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die ganze Datei wird neu geschrieben und verschlüsselt. Seiten, Kommentare und Formulare bleiben, wie sie sind.
- Eine digitale Signatur übersteht das nicht: Ein signiertes Dokument lässt sich nur als Kopie speichern, und die Signaturen der Kopie sind ungültig. Das Dokument zuerst einschränken und danach [signieren](/help/tool-protect-sign); das Signieren mit einer neuen Signatur braucht **Dokumentinhalte ändern** und **Kommentare und Formularfelder bearbeiten** oder das Besitzerpasswort.
- Ein Dokument mit einer Deklaration als PDF/A (das Format für Archive) verliert die Deklaration. Eine Deklaration als PDF/UA (barrierefreie Dokumente) bleibt.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Anzeige | Abhilfe |
| --- | --- |
| **Einschränkungen anwenden** ist grau | Die Statusleiste unten lesen. Meist fehlt das Besitzerpasswort oder seine Wiederholung |
| *Ein anderes Passwort als das Passwort zum Öffnen verwenden – sonst erhalten alle Leser Besitzerzugriff* | Ein anderes Besitzerpasswort tippen |
| **Nichts ist eingeschränkt** | Alle Aktionen sind angehakt. Das Häkchen entfernen bei allem, was nicht erlaubt sein soll |
| **Besitzerpasswort erforderlich** | Das Dokument ist schon geschützt. Sein Besitzerpasswort eingeben; das Passwort zum Öffnen genügt nicht |
| **Die Sicherheit kann nicht geändert werden** | Das Dokument ist mit einem Zertifikat verschlüsselt, das es nicht erlaubt |

Ein verlorenes Besitzerpasswort lässt sich nicht wiederherstellen. Es an einem sicheren Ort aufbewahren oder das Original ohne Einschränkungen behalten.
