---
title: Farbverwaltung
category: settings
order: 17
summary: Wie PDF4QT die Farben von Dokumenten für Bildschirm und Drucker umwandelt – ICC-Profile, Rendering-Absichten und die Einstellungen unter Einstellungen › Farbverwaltung.
keywords: farbverwaltung, farbmanagement, farbprofil, icc-profil, generisch, rendering-absicht, wahrnehmungsbezogen, relativ farbmetrisch, absolut farbmetrisch, sättigung, genauigkeit, farbanpassung, weisspunkt, xyz-skalierung, schwarzpunktkompensation, weisses papier, ausgabeabsicht, ausgabebedingung, grau, profilordner, farbgenauigkeit, druckvorstufe, color management, cms, icc, icc profile, color profile, little cms, lcms, generic, rendering intent, perceptual, relative colorimetric, absolute colorimetric, saturation, accuracy, chromatic adaptation, white point, bradford, cat02, cat97, xyz scaling, black point compensation, white paper, output intent, pdf/x, pdf/a, srgb, adobe rgb, cmyk, gray, profile folder, color accuracy, prepress
related: /settings/color-management, /help/settings, /help/color-modes, /help/settings-advanced
---
[Einstellungen › Farbverwaltung](/settings/color-management) legt fest, wie die Farben eines Dokuments in die Farben von Bildschirm und Drucker umgewandelt werden.

> [!TIP] Die meisten müssen hier nie etwas ändern
> Mit den Standardwerten werden die Farben gewöhnlicher Dokumente richtig angezeigt. Nur ändern bei Arbeiten für die Druckvorstufe, bei Proofs oder mit kalibrierten Farbprofilen – oder wenn es jemand empfiehlt, der den eigenen Farbablauf kennt.

## Häufige Aufgaben {#frequent-tasks}

| Ziel | Vorgehen |
| --- | --- |
| Sehen, wie ein Dokument gedruckt aussieht | Das Werkzeug [Farbprobe](/help/tool-review-soft-proof) verwenden. Es zeigt die Seite in den Farben der Druckmaschine, ohne dass eine Einstellung geändert wird |
| CMYK-Dokumente in den Farben der eigenen Druckerei sehen | Das ICC-Profil der Druckerei in einen Ordner legen, diesen Ordner bei **Zusätzlicher Profilordner** wählen und danach das Profil bei **Geräte-CMYK-Farbprofil** |
| Gleiche Farben wie in einem anderen Programm erhalten | Die gleichen Geräteprofile und die gleiche Rendering-Absicht wählen wie in jenem Programm |
| Seiten schneller zeichnen | Bei **Genauigkeit** den Wert **Niedrig** wählen |
| Zum ursprünglichen Zustand zurückkehren | Oben im Abschnitt auf **Standard wiederherstellen** klicken |

## Was Farbverwaltung ist {#what-color-management-is}

Ein Dokument beschreibt seine Farben mit Zahlen. Die gleichen Zahlen sehen aber auf verschiedenen Geräten verschieden aus. Die RGB-Farbe 255, 0, 0 ist auf einem billigen Monitor ein anderes Rot als auf einem Monitor mit grossem Farbumfang oder auf Papier. Eine CMYK-Farbe – also die Druckfarben einer Druckmaschine – hat auf dem Bildschirm gar keine genaue Entsprechung.

Ein **ICC-Profil** beschreibt ein Gerät oder einen Farbraum: welche wirkliche Farbe jede seiner Zahlen bedeutet. Mit dem Profil der Dokumentfarben und dem Profil des Bildschirms wandelt die Farbverwaltung jede Farbe so um, dass sie möglichst nahe an der Absicht des Autors liegt. Die Einstellungen bestimmen, welche Engine die Farben umwandelt, welche Profile sie verwendet und was mit Farben geschieht, die der Bildschirm nicht zeigen kann.

Die Umwandlung gilt für die Seiten auf dem Bildschirm und für das Drucken. Das Dokument wird dabei nie verändert.

## Farbverwaltung {#color-management}

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Farbverwaltungssystem](/settings/color-management#color-management-system) | Die Engine, die die Farben umwandelt: **Generisch** oder **Little CMS** (die Version wird angezeigt) | Little CMS |
| [Rendering-Absicht](/settings/color-management#rendering-intent) | Umgang mit Farben, die ausserhalb des Farbumfangs des Bildschirms liegen | Automatisch |
| [Genauigkeit](/settings/color-management#accuracy) | Genauigkeit der Umwandlung: Niedrig, Mittel oder Hoch | Mittel |
| [Methode der Farbanpassung](/settings/color-management#color-adaptation-method) | Anpassung von Farben, die mit einem anderen Weisspunkt festgelegt sind: Keine, XYZ-Skalierung, CAT97-Matrix, CAT02-Matrix oder Bradford-Methode | Bradford-Methode |
| [Schwarzpunktkompensation](/settings/color-management#black-point-compensation) | Bildet das tiefste Schwarz des Dokuments auf das tiefste Schwarz des Bildschirms ab | Ein |
| [Weisses Papier in Farbe umgewandelt](/settings/color-management#white-paper-color-transformed) | Zeigt das Papier im Weiss des Profils statt in reinem Weiss | Aus |
| [Ausgabebedingung des Dokuments berücksichtigen](/settings/color-management#consider-document-output-intents) | Verwendet das Farbprofil, das das Dokument für seine Ausgabe mitbringt | Ein |

**Generisch** wandelt die Farben mit einfachen Formeln und ohne ICC-Profile um. Das ist etwas schneller, aber die Farben sind weniger genau, und in Dokumente eingebettete ICC-Profile werden nicht verwendet. Bei «Generisch» sind alle anderen Einstellungen des Abschnitts deaktiviert. **Little CMS** ist die quelloffene Farb-Engine, die ICC-Profile verwendet. Am besten dabei bleiben, ausser das Tempo ist wichtiger.

**Genauigkeit** – «Hoch» ergibt die genausten Farben, braucht beim Zeichnen der Seiten aber mehr Speicher und Zeit. «Niedrig» ist am schnellsten und am ungenausten. «Mittel» ist ein guter Kompromiss.

**Methode der Farbanpassung** gilt für Farben, die das Dokument mit dem Weisspunkt eines anderen Lichts festlegt (zum Beispiel mit dem Weiss einer Lampe mit 5000 K statt mit Tageslicht). Die Methode verschiebt diese Farben so, dass Weiss auf dem Bildschirm weiss aussieht. Fachleute wählen meist Bradford; die anderen Methoden ergeben leicht andere Resultate.

**Schwarzpunktkompensation** erhält die Details in dunklen Bereichen. Ohne sie würden die dunkelsten Töne eines Dokuments, die der Bildschirm nicht dunkler zeigen kann, zu einem einzigen Schwarz verschmelzen.

**Weisses Papier in Farbe umgewandelt** zeigt das Weiss der Seite so, wie es das RGB-Farbprofil des Geräts sieht, samt der Tönung seines Weisspunkts – zum Beispiel ein leicht gelbliches Weiss bei einem Profil mit dem wärmeren Weiss D50. Ausgeschaltet ist das Papier immer rein weiss.

**Ausgabebedingung des Dokuments berücksichtigen** – Dokumente für den Druck (PDF/X) oder für die Archivierung (PDF/A) enthalten oft das ICC-Profil des Geräts, für das sie erstellt wurden (ihre *Ausgabebedingung*). Ist diese Einstellung eingeschaltet, verwendet PDF4QT dieses Profil anstelle des unten gewählten Geräteprofils der gleichen Art. Meistens ersetzt dann das CMYK-Profil einer Druckmaschine das Geräte-CMYK-Farbprofil; bei den anderen Arten bleiben die eigenen Profile. Ausschalten, um das Dokument mit den eigenen Profilen zu sehen.

## Rendering-Absichten {#rendering-intents}

Ein Bildschirm kann nicht jede Farbe eines Dokuments zeigen, und ein Drucker kann nicht jede Farbe eines Bildschirms drucken. Die Rendering-Absicht bestimmt, was mit den Farben geschieht, die ausserhalb des Farbumfangs liegen:

| Absicht | Was sie bewirkt | Geeignet für |
| --- | --- | --- |
| Automatisch | Verwendet die Absicht, die das Dokument für jedes Bild und jede Grafik angibt; ohne Angabe «Wahrnehmungsbezogen» | Alle Dokumente (empfohlen) |
| Wahrnehmungsbezogen | Verschiebt alle Farben ein wenig, damit ihr Verhältnis zueinander erhalten bleibt und nichts abgeschnitten wird | Fotos |
| Relativ farbmetrisch | Lässt darstellbare Farben genau so, wie sie sind, und verschiebt die anderen zur nächstmöglichen Farbe; Weiss bleibt weiss | Logos, Markenfarben, Proofs |
| Absolut farbmetrisch | Wie «Relativ farbmetrisch», ahmt aber auch das Weiss der Quelle nach, zum Beispiel die Tönung eines Papiers | Nachahmen von Papier in Proofs |
| Sättigung | Hält die Farben lebendig und kräftig, die Genauigkeit kommt erst an zweiter Stelle | Diagramme und Geschäftsgrafiken |

Jede andere Absicht als «Automatisch» übersteuert die Absichten des Dokuments überall.

Die Absichten unterscheiden sich nur, wenn ein Profil sie getrennt beschreibt – typischerweise CMYK-Profile von Druckmaschinen. Die einfachen eingebauten Profile (sRGB und die anderen Grau- und RGB-Profile der Listen) behandeln «Wahrnehmungsbezogen», «Relativ farbmetrisch» und «Sättigung» gleich. Ein Unterschied ist dort vor allem bei «Absolut farbmetrisch» zu sehen.

## Farbprofile {#color-profiles}

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| [Ausgabefarbprofil](/settings/color-management#output-color-profile) | Der Farbraum des Bildschirms | sRGB |
| [Graues Farbprofil des Geräts](/settings/color-management#device-gray-color-profile) | Die Bedeutung der Graufarben von Dokumenten ohne Profil | Grau D65, γ = 2,2 |
| [RGB-Farbprofil des Geräts](/settings/color-management#device-rgb-color-profile) | Die Bedeutung der RGB-Farben von Dokumenten ohne Profil | sRGB |
| [Geräte-CMYK-Farbprofil](/settings/color-management#device-cmyk-color-profile) | Die Bedeutung der CMYK-Farben (Druckfarben) von Dokumenten ohne Profil | Das erste CMYK-Profil des Systems |
| [Zusätzlicher Profilordner](/settings/color-management#additional-profile-directory) | Ein Ordner mit eigenen ICC-Profilen | Keiner |

Die meisten Farben gewöhnlicher Dokumente haben kein eigenes Profil – es sind einfache Grau-, RGB- oder CMYK-Zahlen. Die drei Geräteprofile sagen, was diese Zahlen bedeuten. Farben mit eingebettetem ICC-Profil verwenden immer ihr eigenes Profil.

Die Listen bieten die eingebauten Profile von PDF4QT an, dazu die im System installierten Profile und die Profile des zusätzlichen Ordners. Die installierten Profile sind unter Windows jene des Windows-Farbsystems. Unter Linux sind es die Dateien `*.icc` und `*.icm` in `/usr/share/color/icc`, `~/.local/share/icc` (oder `$XDG_DATA_HOME/icc`), `color/icc` in den Datenordnern des Systems (`/usr/local/share`, `/usr/share` oder `$XDG_DATA_DIRS`), `~/.color/icc` und `/var/lib/colord/icc`. Unter macOS sind es jene in `~/Library/ColorSync/Profiles`, `/Library/ColorSync/Profiles`, `/System/Library/ColorSync/Profiles` und `/Network/Library/ColorSync/Profiles` – jeweils mit den Unterordnern:

- **Grau** – Grau D65, D50 oder D93 (das Weiss von Tageslicht, einer Lampe mit 5000 K und ein kühles Blauweiss), jeweils mit Gamma 2,2 oder linear.
- **RGB** – sRGB (der Standard für Bildschirme und das Web), HDTV (ITU-R BT.709), Adobe RGB 1998, PAL / SECAM, NTSC, Adobe Wide Gamut RGB und ProPhoto RGB.
- **CMYK** – nur die Profile des Systems und des eigenen Ordners. Ist keines vorhanden, bietet die Liste **Keines (einfache Umwandlung)** an: Die Druckfarben werden dann mit einer einfachen Formel umgewandelt.
- **Ausgabe** – nur sRGB, das zu fast jedem Bildschirm passt.

Das CMYK-Profil der eigenen Druckmaschine wählen (zum Beispiel ein FOGRA- oder GRACoL-Profil), um zu sehen, wie CMYK-Dokumente gedruckt aussehen. Wirken die RGB-Farben eines Dokuments zu matt oder zu kräftig, das RGB-Profil wählen, das der Autor verwendet hat.

Während die Listen gelesen werden, erscheint ein gewähltes Profil als *Profile werden geladen…*. Ein Profil, das es nicht mehr gibt – zum Beispiel aus einem entfernten Ordner –, erscheint als *(nicht verfügbar)*. Dann ein anderes Profil wählen; bis dahin werden die Farben dieser Art mit einer einfachen Formel umgewandelt.

## Eigene Profile {#your-own-profiles}

**Zusätzlicher Profilordner** fügt den Listen die ICC-Profile (Dateien `*.icc`) eines frei gewählten Ordners hinzu. Auf **Durchsuchen…** klicken, um den Ordner zu wählen. Der Ordner wird bei jedem Öffnen der Farbverwaltung neu gelesen.

Damit PDF4QT schnell und sicher bleibt, wird ein Ordner in diesen Fällen nicht gelesen:

- Er liegt auf einem anderen Computer im Netzwerk.
- Er enthält mehr als 1000 Dateien oder mehr als 64 Profile.
- Ein Profil ist grösser als 8 MB, oder alle Profile zusammen sind grösser als 64 MB.
- Er existiert nicht oder ist kein Ordner.

In der Zeile steht dann, warum der Ordner nicht gelesen wird. Angeboten werden in diesem Fall nur die eingebauten Profile und jene des Systems.
