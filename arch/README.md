# PDF4QT architecture

High-level documentation: the modules, the main flows of data and threads, and what the code does not show - why a mechanism exists, decisions of the owner, pitfalls of Qt. Classes, functions and test cases are in the code. The rules are in [CLAUDE.md](../CLAUDE.md).

| File | Content |
| --- | --- |
| [build.md](build.md) | Configuration, precompiled headers, moc, the kernels of the renderer and their gate, the packages of Windows, the icon, the trees of the development machine |
| [checks.md](checks.md) | Who runs which check; ASan / UBSan, valgrind, TSan / helgrind / drd, coverage |
| [tests.md](tests.md) | One row per test executable, facts needed to run them |
| [layering.md](layering.md) | Modules, data and threads, the new application, the MCP library |
| [document-model.md](document-model.md) | Immutable objects and documents, modifications, writing, errors |
| [rendering.md](rendering.md) | The content processor and its consumers, the tile renderer, caches, the widget layer |
| [content-editing.md](content-editing.md) | Edit Content: content tree, session and commands, writer rules, GUI, MCP, appender |
| [ocr.md](ocr.md) | OCR core, engine, text layer, models |
| [scanner.md](scanner.md) | Scan to PDF: the library of the scanners, threads, why no system window can open |
| [fluent-style.md](fluent-style.md) | Style and components of the GUI overhaul, Qt pitfalls |
| [conventions.md](conventions.md) | Details and reasons of the conventions |
