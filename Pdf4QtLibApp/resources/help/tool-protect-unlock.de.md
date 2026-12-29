---
title: Passwort entfernen
category: tools
order: 54
summary: Die Verschlüsselung eines Dokuments entfernen, auf das Zugriff besteht.
keywords: passwort entfernen, ohne passwort öffnen, passwort wegnehmen, entsperren, entschlüsseln, sicherheit entfernen, einschränkungen entfernen, drucken erlauben, kopieren erlauben, verschlüsselung entfernen, schutz aufheben, besitzerpasswort, passwort vergessen, remove password, open without a password, take the password away, unlock, decrypt, remove security, remove restrictions, allow printing, allow copying, remove encryption, unprotect, owner password, forgotten password
related: /tools/protect.unlock, /tools/protect.password, /tools/protect.permissions, /help/tools
---
«Passwort entfernen» schreibt das Dokument ganz ohne Schutz: Es öffnet sich ohne Passwort, und alle können es drucken, kopieren und ändern. Das Werkzeug entfernt auch die Einschränkungen eines Dokuments, das sich ohne Passwort öffnet, und die Verschlüsselung mit einem Zertifikat.

**PDF4QT knackt keine Passwörter.** Nötig ist das Besitzerpasswort des Dokuments oder das Zertifikat, für das es verschlüsselt ist.

### Schritt für Schritt {#step-by-step}

1. Dokument mit seinem Passwort öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Passwort entfernen** wählen. Oder **Ctrl+K** drücken, *passwort entfernen* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Öffnet sich der Dialog **Besitzerpasswort erforderlich**, das Besitzerpasswort eingeben und auf **Entsperren** klicken. Er öffnet sich, wenn das beim Öffnen verwendete Passwort nicht das Besitzerpasswort ist.
3. Die Karte **Was sich ändert** zeigt die Verschlüsselung, das Passwort und die Berechtigungen vorher und nachher.
4. Auf **Schutz entfernen** klicken (oder **Ctrl+Enter** drücken).
5. Wählen, was mit dem Ergebnis geschieht, und bestätigen. **Als Kopie speichern** ist empfohlen: Das geschützte Original bleibt, wie es ist, und der Name der Kopie endet mit *_unprotected*.

> [!WARNING] Das Ergebnis kann jeder lesen
> Den Schutz nur entfernen, wenn der Inhalt ihn nicht mehr braucht, und darauf achten, wo die Kopie gespeichert wird.

### Welches Passwort nötig ist {#which-password-do-i-need}

| Das Dokument | Was es braucht |
| --- | --- |
| Fragt beim Öffnen nach einem Passwort | Das **Besitzerpasswort**. Hat der Autor überall dasselbe Passwort verwendet, ist es das schon bekannte, und es öffnet sich kein Dialog |
| Öffnet sich ohne Passwort, erlaubt aber kein Drucken, Kopieren oder Ändern | Das **Besitzerpasswort**. Nur der Autor kennt es |
| Ist mit einem Zertifikat verschlüsselt | Das Zertifikat (.pfx), mit dem es geöffnet wird, und dieses muss die Änderung erlauben. Ein mit [Mit Zertifikat verschlüsseln](/help/tool-protect-certificate-encrypt) erstelltes Dokument erlaubt sie nur, wenn dabei alle Berechtigungen angehakt blieben |

Der Bereich **Aktueller Schutz** links zeigt den Stand: **Aktueller Zugriff** ist *Besitzer*, wenn sich der Schutz entfernen lässt, und *Leser*, wenn das Besitzerpasswort fehlt. Bei einem Zertifikat nennt **Öffnen kann** dessen Inhaber.

Ein vergessenes Passwort kann niemand wiederherstellen. Nach einer anderen Kopie des Dokuments suchen oder den Autor fragen.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die ganze Datei wird ohne Verschlüsselung neu geschrieben. Seiten, Kommentare und Formulare bleiben, wie sie sind.
- Eine digitale Signatur übersteht das nicht: Ein signiertes Dokument lässt sich nur als Kopie speichern, und die Signaturen der Kopie sind nicht gültig.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| **Das ist nicht das Besitzerpasswort** | Es wurde das Passwort zum Öffnen eingegeben, oder es ist ein Tippfehler. Caps Lock prüfen und nochmals versuchen |
| **Der Schutz kann nicht entfernt werden** | Das Zertifikat, mit dem das Dokument geöffnet wurde, erlaubt es nicht. Kein Passwort hilft; den Autor um eine andere Kopie bitten |
| **Dieses Dokument ist nicht geschützt**, **Schutz entfernen** ist grau | Es gibt nichts zu entfernen: Das Dokument hat kein Passwort, keine Verschlüsselung und keine Einschränkungen |
| Das Werkzeug ist im Bereich grau | Das Dokument ist gegen Änderungen gesperrt. Das ist nicht dasselbe wie mit einem Passwort geschützt. Siehe [Das Dokument ist gesperrt](/help/tools#the-document-is-locked) |

Um stattdessen ein anderes Passwort zu setzen, [Mit Passwort schützen](/help/tool-protect-password#change-the-password) verwenden: Es ersetzt das alte in einem Schritt.
