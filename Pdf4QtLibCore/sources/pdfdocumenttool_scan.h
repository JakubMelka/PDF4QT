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

#ifndef PDFDOCUMENTTOOL_SCAN_H
#define PDFDOCUMENTTOOL_SCAN_H

#include "pdfdocumenttool.h"
#include "pdfscannedpage.h"

#include <vector>

namespace pdf
{

/// The tool Scan to PDF (convert.scan; Figma 337:2851 and the frames convert-scan*, GUI_overhaul/newapp_tools_scan.md
/// 6.5): the scanned pages become a new document or are added after the last page of the open document. It never talks
/// to a scanner (that is Pdf4QtScanner): its pages are coded already and are written unchanged.
///
/// THE PAGES ARE GIVEN BY THE CONSTRUCTOR, not by a parameter: they are files in the temporary folder, which no text
/// can name. The GUI makes an instance with its pages for every run (PDFAppToolRunEnvironment::runTool, as Recognize
/// Text); the registered instance has none and refuses to run. No assistant sees the tool
/// (PDFAppMcpCatalogTools::getExcludedToolIds).
///
/// Parameters: destination decides the kind of the result (getResultKind). The others - the scanner, the source, the
/// mode, the resolution, the paper, the quality - do not change the result: the pages were scanned with them. They are
/// parameters, so the last values of an accepted result are remembered as those of every tool.
///
/// Result: new-document = a New document with its written bytes, "Scan.pdf"; add-to-document = a Changed document (an
/// incremental update, PDFDocumentMerger::insert: the object numbers stay, a certified document loses its
/// certification as with Insert Pages). Facts "pages", "size" (new document) or "document" (added pages), "scannedAt".
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentToolScan : public PDFDocumentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentToolScan)

public:
    static constexpr const char* TOOL_ID = "convert.scan";

    /// Names of the parameters
    static constexpr const char* PARAMETER_DESTINATION = "destination";
    static constexpr const char* PARAMETER_DEVICE = "device";
    static constexpr const char* PARAMETER_SOURCE = "source";
    static constexpr const char* PARAMETER_MODE = "mode";
    static constexpr const char* PARAMETER_RESOLUTION = "resolution";
    static constexpr const char* PARAMETER_PAPER = "paper";
    static constexpr const char* PARAMETER_QUALITY = "quality";

    static constexpr const char* DESTINATION_NEW_DOCUMENT = "new-document";
    static constexpr const char* DESTINATION_ADD_TO_DOCUMENT = "add-to-document";

    static constexpr int DEFAULT_RESOLUTION = 300;
    static constexpr int MINIMUM_RESOLUTION = 1;
    static constexpr int MAXIMUM_RESOLUTION = 9600;

    /// Longest identifier of a scanner
    static constexpr int MAXIMUM_DEVICE_LENGTH = 1024;

    /// A page of the result
    struct Page
    {
        PDFScannedPage page;
        PageRotation turn = PageRotation::None;     ///< Turn of the user clockwise: /Rotate of the page (ISO 32000-2, Table 31), the picture and its page stay as they were scanned
    };

    PDFDocumentToolScan() = default;

    /// The tool of one run
    /// \param pages The pages in their order
    explicit PDFDocumentToolScan(std::vector<Page> pages);

    const std::vector<Page>& getPages() const { return m_pages; }

    /// The pages are added to the open document
    static bool isAddedToDocument(const QVariantMap& parameters);

    virtual QString getId() const override;
    virtual PDFDocumentToolParameterDefinitions getParameters() const override;
    virtual PDFDocumentToolResultKind getResultKind(const QVariantMap& parameters) const override;
    virtual PDFDocumentToolPreselectedResult getPreselectedResult(const QVariantMap& parameters) const override;
    virtual PDFDocumentToolSignatureImpact getSignatureImpact(const QVariantMap& parameters) const override;
    virtual bool isPageChange(const QVariantMap& parameters) const override;

    /// Assemble (bit 11) for pages added to the document, none for a new one
    virtual std::vector<PDFSecurityHandler::Permission> getRequiredPermissions(const QVariantMap& parameters) const override;
    virtual std::vector<PDFDocumentToolParameterError> validate(const PDFDocumentToolContext& context, const QVariantMap& parameters) const override;
    virtual PDFDocumentToolResult execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const override;

private:
    /// The document of the pages alone, std::nullopt and the reason (empty = canceled)
    std::optional<PDFDocument> createPagesDocument(const PDFOperationControl* control, PDFProgressSink* progress, QString* errorMessage) const;

    /// "300 dpi, color" when every page has the same, else "different settings"
    QString getScannedAtText() const;

    std::vector<Page> m_pages;
};

}   // namespace pdf

#endif // PDFDOCUMENTTOOL_SCAN_H
