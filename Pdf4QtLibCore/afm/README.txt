Adobe Core 14 AFM font metrics
==============================

The 14 files *.afm of this folder are the Adobe Font Metrics files of the 14 standard
fonts of PDF. PDF4QT reads the widths of the glyphs from them (by the glyph name) for a
standard Type 1 font, whose font dictionary has no /Widths. The files hold metrics only,
no glyph outlines.

Origin
------

Archive:     https://download.macromedia.com/pub/developer/opentype/tech-notes/Core14_AFMs.zip
             (the download host of Adobe; no third-party mirror was used)
Downloaded:  2026-11-28
SHA-256:     8c892c3c49553cfd2d2a27c4495b4bb12e2875115be7fd127ed3876df19d8654

The archive holds 15 files: the 14 AFM files and MustRead.html, the license of Adobe.
All 15 files are stored here byte for byte as they are in the archive: nothing is added,
removed or converted, and the line endings are those of the archive (.gitattributes marks
the files -text). They carry no license header of PDF4QT.

License
-------

MustRead.html is the license of the AFM files; LICENSE.txt holds its text as plain text.
The copyright notices of Adobe are inside of each AFM file (the lines Comment Copyright
and Notice). The license requires, that the AFM files are not distributed without
MustRead.html, and that every modification of a file is noted prominently in the modified
file. Therefore:

- the files are never modified (a changed file would have to say so inside of itself),
- afm.qrc of Pdf4QtLibCore holds the 14 AFM files and MustRead.html together, so the
  library never carries the data without the license,
- 3rdparty_licenses/Adobe_Core14_AFM_license.txt is copied into every build and
  installation.

SHA-256 of the files
--------------------

521e0d7c7521efd4be78a5a9c5398e4c67d0771e396115b0346bc4ef74ada53d  Courier.afm
ad0150d4bedcc8877742bf94251fcec13e348dd599d4603f679d92027d1e6e99  Courier-Bold.afm
cb82e69ef5f6d421e8f404fe00bb0d993425aae79725331d0ebf847e94e97e92  Courier-BoldOblique.afm
b27103b2a2ef6030c110626597e2ab47bb8279075a039ab9170facb0aa1f70e1  Courier-Oblique.afm
da33f1870474c8e68bfe3e2353ff107ab6c6eea1f9836ce2aaf1e1a07b17982f  Helvetica.afm
b880d96baf56d0cc059f258f60b4d764ef49b555ab9db294b959c0016dee41f2  Helvetica-Bold.afm
69984a35ca26973a39f261cf83e0d367ea2e6517c590b0b030d4d4a219d9c269  Helvetica-BoldOblique.afm
b4609b71b660a392ac09df35060271a876c2ce66617dd83bf826f742bb9d9721  Helvetica-Oblique.afm
be71e055bb2551a6fc8b60dcf094bf40357858980abde86f76cc9a3c144d5403  MustRead.html
3d2128a820375a10de9bc8bf6cfb15ded482c01ca0f95cc0b3277f37ec8bde66  Symbol.afm
b4a000ed85cb22c6cdd985aa0fd3f6f78ed5079b7c6860dc4f0234e0d0e3c522  Times-Bold.afm
93c4744ba955215de02c4aae0b777133442ada2f7ab5a2af30a040b792b3c55d  Times-BoldItalic.afm
ed37fa2e6a67b5b17dfd47f36fc7e90df32891a4408860dbc8d4cbbe9959e242  Times-Italic.afm
768e1cabea085d489a63da3e80b96bc5abf0ec98d3073c9b4d6ba76e7bccba64  Times-Roman.afm
a32565c90afd1b57a7008fc567b78d95cf1c22adff5e086094d666d88b039859  ZapfDingbats.afm
