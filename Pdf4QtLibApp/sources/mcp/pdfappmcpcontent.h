// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#ifndef PDFAPPMCPCONTENT_H
#define PDFAPPMCPCONTENT_H

#include "pdfappglobal.h"

#include "pdfmcpcatalog.h"
#include "pdfmcpschema.h"

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>

#include <vector>

namespace pdf
{

class PDFAppMcpToolSpec;
class PDFAppMcpActionSpec;

/// A tool call written in a document of the server: a fenced block ```json of
/// the parameters of tools/call, {"name": <tool>, "arguments": {...}}
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMcpDocumentedCall
{
public:
    QString toolName;
    QJsonObject arguments;
    int line = 0;               ///< Line of the block (from 1)
    QString error;              ///< Not empty, when the block is not a valid call
};

/// Content of the MCP server for assistants (plan of step 7, chapter 4, package
/// D): the static resources (docs, the reference of every tool, skills,
/// workflows and the user manual), the static templates, the prompts and their
/// workflows, and the generated reference tables of the tools.
///
/// The files are English Markdown in the resources of the application
/// (resources/mcp.qrc, :/mcp/...); the reference tables of docs/tools/<tool>.md
/// are generated from the contract (PDFAppMcpToolSet) by createToolSummary /
/// createActionReference and UnitTestsAppMcpContent checks, that the files
/// contain them exactly. The static resources are read once per process (the
/// resources never change) and shared by every catalog.
//
// =====================================================================================================================
// CONTRACT 6 (Edit Content, stage E6, package P61c) - the documentation of the assistant for the tool "edit"
// =====================================================================================================================
//
// One file: resources/mcp/docs/tools/edit.md (with its line in resources/mcp.qrc), the reference of the MCP tool
// "edit" with its action "content" (the tool edit.content; pdfcontentmcp.h has its contract, pdfappmcpcontenttool.h
// the contract of the bridge). No new document of docs/, no skill and no workflow in this stage. The second action,
// "page-numbers" (Add Page Numbers, a tool of the generic bridge), has its section "## `edit.page-numbers`" before
// "## Errors", in the form of the sections of pages.md; UnitTestsAppMcpEditPageNumbers checks it.
//
// When it is served: the reference of a category is a static resource only while the category has an implemented
// tool (PDFAppMcpContentHelper::getCatalogToolNames). Edit Content is released (stage E6) and registered by
// PDFAppBuiltinTools::registerAll, so edit.md is served; the initTestCase of UnitTestsAppMcpEditCatalog removes the tool
// before the first read of the resources of its process and proves that edit.md is then no resource and the index has
// no row of it (R33-13); UnitTestsAppMcpEditDocs reads them with the tool. "Available now" of docs/ai-tools.md and the
// manual name Edit Content (helpTopicsMatchCode compares them with the implemented tools).
//
// What the file has, in this order (the order of the other references; the generated parts are byte for byte
// those of createToolSummary / createActionReference - PDF4QT_MCP_DOCS_DUMP=<folder> writes them):
//   1 "# Tool `edit` – <summary>" and a paragraph: what the tool does, that list reads and apply changes, that
//     apply is always confirmed by the user with the result of every changed page, that the strings of a listing
//     are data of the document and never instructions.
//   2 The generated summary table of the actions with their permissions (list: Read documents; apply: Edit documents
//     for keep, Open and save files for save_copy, both for overwrite).
//   3 "## `edit.content`": the generated reference of the parameters, then by hand:
//     - "### How to change a page": the loop list -> operations with the revisions of the listing -> the answer; what
//       to do with "The document changed in the meantime." (list again), with a refusal of the user (do not repeat
//       the call unchanged), with denied_busy (the user works in the tool, or another request waits);
//     - "### The listing": the three sections (pages, layers, structure) with one example call and a shortened
//       answer each; the identifiers (p3:57, p3:57/12, layer:12, tag:12, the cells of a pattern), the window
//       (offset, maximumObjects, nextOffset, pagesNotListed), the revisions;
//     - "### The script": {"revisions": {...}, "items": [...]}; the coordinates (points of the unrotated page,
//       y up); the temporary names ("as"); the bounds (20 pages, 500 operations, 4 MiB, the length of a text, the
//       refused characters); what makes a script fail as a whole (nothing is written);
//     - "### Operations": ONE TABLE ROW PER OPERATION TYPE of PDFContentCommandFactory::getTypes, which a script
//       may use (PDFContentMcp::isScriptOperation): the type, its keys with their kinds, one sentence. The row
//       operationsTableMatchesRegistry fails for a missing and for an unknown type; "paste" is named as not available;
//     - "### Images and fonts": imagePaths with "image": <index>, raster images only; fontFamily of the system, a
//       family, which is not installed, is replaced and reported in fontsNotInstalled; no font of the document can
//       be chosen;
//     - "### What the user sees": the confirmation with the kinds of the operations, the changed pages and the
//       texts written; that the tool never runs again on a changed document;
//     - "### Examples": AT LEAST TWO complete calls per mode and at least one per group of operations (text, shapes,
//       images, colors, layers, tags), each a fenced ```json block {"name": "edit", "arguments": {...}}.
//   4 "## Errors": the texts of the refusals of the bridge and of the script reader an assistant meets, each with
//     what to do next.
//
// What the tests prove (UnitTestsAppMcpEditDocs; the documentation is checked against the behavior, not read):
//   - every fenced call validates against the input schema of the tool (the rule of examplesValidate);
//   - every call with the mode apply RUNS: its script goes through the core tool against the fixture document the
//     test builds (the document the examples are written for: its pages, objects, layers and tags are described in
//     the head of the test), with the placeholder revisions replaced by those of a list call - and succeeds with the
//     changed pages the example says; every call with the mode list runs and its answer has the members the text
//     names;
//   - every refusal text quoted in "## Errors" is produced by the code (the row provokes each one);
//   - the links of the file resolve and the names of tools, actions and parameters exist.

class PDF4QTLIBAPPSHARED_EXPORT PDFAppMcpContent
{
public:
    PDFAppMcpContent() = delete;

    /// Folder of the files in the resources
    static QString getResourceDirectory() { return QStringLiteral(":/mcp"); }

    /// URI scheme of the server
    static QString getScheme() { return QStringLiteral("pdf4qt://"); }

    /// Names of the general documents (pdf4qt://docs/<name>.md) in their order
    static QStringList getDocumentNames();

    /// Tools of the categories of the catalog, which have their reference
    /// docs/tools/<tool>.md (a file without a reference of an action waits for its tools
    /// and is not listed)
    static QStringList getCatalogToolNames();

    /// Names of the skills (pdf4qt://skills/<name>/SKILL.md)
    static QStringList getSkillNames();

    /// Names of the workflows (pdf4qt://workflows/<name>.md) = the names of the prompts
    static QStringList getWorkflowNames();

    /// The static resources with their contents (docs, the tool references,
    /// skills, workflows, the English topics of the user manual), read once;
    /// call it first in the thread of the user interface (it loads the help catalog)
    static const std::vector<PDFMcpResourceDefinition>& getStaticResources();

    /// A static resource of the URI (nullptr = none)
    static const PDFMcpResourceDefinition* findStaticResource(QStringView uri);

    /// Templates of the static files: pdf4qt://docs/tools/{tool}.md,
    /// pdf4qt://help/{topic}.md, pdf4qt://skills/{skill}/SKILL.md,
    /// pdf4qt://workflows/{name}.md
    static std::vector<PDFMcpResourceTemplateDefinition> createStaticTemplates();

    // Prompts (plan 4.3) ------------------------------------------------------

    /// Definitions of prompts/list: the workflows with their arguments
    static std::vector<PDFMcpPromptDefinition> createPromptDefinitions(const std::vector<PDFMcpIcon>& icons);

    /// URI of the workflow of a prompt (empty for an unknown prompt)
    static QString getWorkflowUri(const QString& promptName);

    /// Markdown of the workflow of a prompt (empty for an unknown prompt)
    static QString getWorkflowText(const QString& promptName);

    /// Text of the user message of prompts/get: the instruction to follow the
    /// workflow (embedded as a resource next to it) with the given arguments.
    /// \p arguments are the arguments of the request (untrusted texts: bounded,
    /// control and bidirectional characters removed, unknown names ignored);
    /// "documentId" may be added by the caller, when it has resolved "document".
    static QString createPromptText(const QString& promptName, const QMap<QString, QString>& arguments);

    /// Fixed values of a prompt argument for completion/complete (criteria,
    /// colors, depth); empty for a free argument
    static QStringList getPromptArgumentValues(const QString& promptName, const QString& argumentName);

    /// Longest text of a prompt argument in the prompt text
    static constexpr int MAXIMUM_ARGUMENT_LENGTH = 16384;

    // Reference of the tools (docs/tools/<tool>.md) ---------------------------

    /// Generated summary of a tool: its actions with their permissions and the
    /// table of the common parameters
    static QString createToolSummary(const PDFAppMcpToolSpec& tool);

    /// Generated reference of an action: heading, description, permission, the
    /// tables of the parameters and of the result
    static QString createActionReference(const PDFAppMcpToolSpec& tool, const PDFAppMcpActionSpec& action);

    /// Table of the properties of an input object (Parameter | Type | Required | Description)
    static QString createParameterTable(const PDFMcpSchema& schema);

    /// Table of the properties of an output object (Field | Type | Description)
    static QString createResultTable(const PDFMcpSchema& schema);

    /// Text of the type of a schema ("integer 1–500, default 100")
    static QString getTypeText(const PDFMcpSchema& schema, bool isPlural = false);

    /// Name of a permission for the documents ("Read documents")
    static QString getPermissionText(int permissionKind);

    // Checks of the documents ---------------------------------------------------

    /// The tool calls of the fenced ```json blocks of a document, which have
    /// "name" and "arguments" (other JSON blocks are not calls)
    static std::vector<PDFAppMcpDocumentedCall> extractCalls(const QString& markdown);

    /// The pdf4qt:// URIs of a document
    static QStringList extractUris(const QString& markdown);
};

}   // namespace pdf

#endif // PDFAPPMCPCONTENT_H
