# Logo of the application

The sources of all pictures of the application. Nothing here is drawn by hand anywhere else.

| File | Use |
| --- | --- |
| `../Pdf4QtApp/app-icon.ico` | Icon on Windows, without a tile: the program, its windows and the installer; a finished file, the same drawing as the two below |
| `app-icon-windows.svg` | The same icon for the package for Microsoft Store, from 50 px |
| `app-icon-windows-small.svg` | The same without gradients: the pictures up to 48 px |
| `app-icon.svg` | Icon on Linux, with a tile: the launchers, and the source of the pictures from 50 px |
| `app-icon-small.svg` | The same without gradients: the pictures up to 48 px |
| `app-icon-dark.svg` | Icon for dark places, not used yet |
| `app-icon.icns` | Icon for macOS, not used yet |
| `symbol-light.svg`, `symbol-dark.svg` | Symbol without a tile inside the application, by the theme (`PDFPreviewPainter::paintLogo`) |
| `symbol-black.svg`, `symbol-white.svg` | Symbol of one color for print and documents |

After a change of an icon run `cmake --build <build tree> --target app_icons`: it draws `Desktop/<size>/*.png` ([AppIconGenerator](../AppIconGenerator/CMakeLists.txt)). The pictures are drawn by Qt SVG: no text, filters or clip paths.

Rules: do not rotate or distort the symbol, add no shadow or outline, leave free space of at least 1/8 of its width around it.
