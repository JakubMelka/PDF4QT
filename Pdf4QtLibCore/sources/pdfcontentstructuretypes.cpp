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

// Edit Content, stage E5: the list of the structure types and of the artifact kinds (pdfcontentstructuretypes.h).

#include "pdfcontentstructuretypes.h"

namespace pdf
{

/// The data of the list. A class private to this file.
class PDFContentStructureTypesHelper
{
public:
    PDFContentStructureTypesHelper() = delete;

    using Info = PDFContentStructureTypeInfo;
    using Category = PDFContentStructureTypeInfo::Category;

    /// A row of the table of the types
    struct Row
    {
        const char* name = nullptr;
        Category category = Category::Other;
        bool isNewInVersion2 = false;
        bool isOffered = false;
        const char* description = nullptr;  ///< QT_TRANSLATE_NOOP of pdf::PDFContentStructureTypes; nullptr: the name is a word and stands alone
    };

    /// A row of the table of the artifact kinds
    struct ArtifactRow
    {
        const char* name = nullptr;
        const char* text = nullptr;         ///< QT_TRANSLATE_NOOP of pdf::PDFContentStructureTypes
    };

    static const std::vector<Row>& getRows()
    {
        // ISO 32000-2:2017, 14.8.4, Tables 364 - 375 in their order; then Annex M (the types PDF 2.0 dropped)
        static const std::vector<Row> rows = {
            { "Document", Category::Document, false, true, nullptr },
            { "DocumentFragment", Category::Document, true, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "document fragment") },
            { "Part", Category::Grouping, false, true, nullptr },
            { "Div", Category::Grouping, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "division") },
            { "Aside", Category::Grouping, true, true, nullptr },
            { "P", Category::Block, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "paragraph") },
            { "H1", Category::Block, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "heading 1") },
            { "H2", Category::Block, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "heading 2") },
            { "H3", Category::Block, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "heading 3") },
            { "H4", Category::Block, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "heading 4") },
            { "H5", Category::Block, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "heading 5") },
            { "H6", Category::Block, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "heading 6") },
            { "H", Category::Block, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "heading") },
            { "Title", Category::Block, true, true, nullptr },
            { "FENote", Category::Block, true, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "footnote or endnote") },
            { "Sub", Category::SubBlock, true, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "subdivision of a block") },
            { "Lbl", Category::Inline, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "label") },
            { "Span", Category::Inline, false, true, nullptr },
            { "Em", Category::Inline, true, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "emphasis") },
            { "Strong", Category::Inline, true, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "strong emphasis") },
            { "Link", Category::Inline, false, true, nullptr },
            { "Annot", Category::Inline, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "annotation") },
            { "Form", Category::Inline, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "form field") },
            { "Ruby", Category::Ruby, false, true, nullptr },
            { "RB", Category::Ruby, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "ruby base text") },
            { "RT", Category::Ruby, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "ruby annotation text") },
            { "RP", Category::Ruby, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "ruby punctuation") },
            { "Warichu", Category::Ruby, false, true, nullptr },
            { "WT", Category::Ruby, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "warichu text") },
            { "WP", Category::Ruby, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "warichu punctuation") },
            { "L", Category::List, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "list") },
            { "LI", Category::List, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "list item") },
            { "LBody", Category::List, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "list item body") },
            { "Table", Category::Table, false, true, nullptr },
            { "TR", Category::Table, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "table row") },
            { "TH", Category::Table, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "table header cell") },
            { "TD", Category::Table, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "table data cell") },
            { "THead", Category::Table, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "table header rows") },
            { "TBody", Category::Table, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "table body rows") },
            { "TFoot", Category::Table, false, true, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "table footer rows") },
            { "Caption", Category::Other, false, true, nullptr },
            { "Figure", Category::Other, false, true, nullptr },
            { "Formula", Category::Other, false, true, nullptr },

            // Known, not offered
            { "Artifact", Category::Other, true, false, nullptr },
            { "Sect", Category::Grouping, false, false, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "section") },
            { "Art", Category::Grouping, false, false, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "article") },
            { "BlockQuote", Category::Grouping, false, false, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "block quotation") },
            { "TOC", Category::Grouping, false, false, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "table of contents") },
            { "TOCI", Category::Grouping, false, false, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "table of contents item") },
            { "Index", Category::Grouping, false, false, nullptr },
            { "NonStruct", Category::Grouping, false, false, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "no structure") },
            { "Private", Category::Grouping, false, false, nullptr },
            { "Quote", Category::Inline, false, false, nullptr },
            { "Note", Category::Inline, false, false, nullptr },
            { "Reference", Category::Inline, false, false, nullptr },
            { "BibEntry", Category::Inline, false, false, QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "bibliography entry") },
            { "Code", Category::Inline, false, false, nullptr }
        };
        return rows;
    }

    static const std::vector<ArtifactRow>& getArtifactRows()
    {
        // ISO 32000-2:2017, 14.8.2.2.2, Table 363: the types, then the subtypes
        static const std::vector<ArtifactRow> rows = {
            { "Pagination", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Pagination") },
            { "Layout", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Layout") },
            { "Page", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Page") },
            { "Background", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Background") },
            { "Header", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Header") },
            { "Footer", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Footer") },
            { "Watermark", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Watermark") },
            { "PageNum", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Page number") },
            { "LineNum", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Line number") },
            { "Redaction", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Redaction") },
            { "Bates", QT_TRANSLATE_NOOP("pdf::PDFContentStructureTypes", "Bates number") }
        };
        return rows;
    }

    /// The number of the artifact rows, which are types (the rest are the subtypes of Pagination)
    static constexpr size_t ARTIFACT_TYPE_COUNT = 4;

    static std::vector<Info> createTypes()
    {
        std::vector<Info> result;
        for (const Row& row : getRows())
        {
            result.push_back(Info{ QByteArray(row.name), row.category, row.isNewInVersion2, row.isOffered });
        }
        return result;
    }

    static const Row* findRow(const QByteArray& name)
    {
        for (const Row& row : getRows())
        {
            if (name == row.name)
            {
                return &row;
            }
        }
        return nullptr;
    }
};

const std::vector<PDFContentStructureTypeInfo>& PDFContentStructureTypes::getTypes()
{
    static const std::vector<PDFContentStructureTypeInfo> types = PDFContentStructureTypesHelper::createTypes();
    return types;
}

std::vector<PDFContentStructureTypeInfo> PDFContentStructureTypes::getOfferedTypes()
{
    std::vector<PDFContentStructureTypeInfo> result;
    for (const PDFContentStructureTypeInfo& info : getTypes())
    {
        if (info.isOffered)
        {
            result.push_back(info);
        }
    }
    return result;
}

std::vector<QByteArray> PDFContentStructureTypes::getMenuTypes()
{
    return { "P", "H1", "H2", "H3", "L", "Table", "Figure", "Span" };
}

const PDFContentStructureTypeInfo* PDFContentStructureTypes::findType(const QByteArray& name)
{
    for (const PDFContentStructureTypeInfo& info : getTypes())
    {
        if (info.name == name)
        {
            return &info;
        }
    }
    return nullptr;
}

QString PDFContentStructureTypes::getDescription(const QByteArray& name)
{
    const PDFContentStructureTypesHelper::Row* row = PDFContentStructureTypesHelper::findRow(name);
    return (row && row->description) ? tr(row->description) : QString();
}

QString PDFContentStructureTypes::getMenuText(const QByteArray& name)
{
    const QString description = getDescription(name);
    const QString text = QString::fromLatin1(name);
    // The name, a middle dot (U+00B7) between two spaces, the description: the form of the frame, not a sentence
    return description.isEmpty() ? text : QStringLiteral("%1 %2 %3").arg(text, QString(QChar(0x00B7)), description);
}

QString PDFContentStructureTypes::getElementText(const QByteArray& type, const QByteArray& standardType)
{
    const QString text = QString::fromLatin1(type);
    if (standardType.isEmpty() || standardType == type)
    {
        return text;
    }
    return tr("%1 (%2)").arg(text, QString::fromLatin1(standardType));
}

bool PDFContentStructureTypes::isOnlyInVersion2(const QByteArray& name)
{
    const PDFContentStructureTypeInfo* info = findType(name);
    if (info)
    {
        return info->isNewInVersion2;
    }

    // Hn, n > 6 (14.8.4.3.3, Table 366; Annex M): H followed by a number without a leading zero
    if (name.size() < 2 || name.size() > 10 || name.front() != 'H' || name.at(1) == '0')
    {
        return false;
    }

    bool isNumber = false;
    const qlonglong level = name.mid(1).toLongLong(&isNumber);
    return isNumber && level > 6 && name.mid(1) == QByteArray::number(level);
}

bool PDFContentStructureTypes::isStandardType(const QByteArray& name)
{
    return findType(name) || isOnlyInVersion2(name);
}

bool PDFContentStructureTypes::isTableCell(const QByteArray& standardType)
{
    return standardType == "TH" || standardType == "TD";
}

bool PDFContentStructureTypes::isTableHeaderCell(const QByteArray& standardType)
{
    return standardType == "TH";
}

bool PDFContentStructureTypes::isTable(const QByteArray& standardType)
{
    return standardType == "Table";
}

std::vector<QByteArray> PDFContentStructureTypes::getArtifactTypes()
{
    std::vector<QByteArray> result;
    const std::vector<PDFContentStructureTypesHelper::ArtifactRow>& rows = PDFContentStructureTypesHelper::getArtifactRows();
    for (size_t i = 0; i < PDFContentStructureTypesHelper::ARTIFACT_TYPE_COUNT; ++i)
    {
        result.emplace_back(rows[i].name);
    }
    return result;
}

std::vector<QByteArray> PDFContentStructureTypes::getArtifactSubtypes(const QByteArray& artifactType)
{
    std::vector<QByteArray> result;
    if (artifactType != "Pagination")
    {
        return result;
    }

    const std::vector<PDFContentStructureTypesHelper::ArtifactRow>& rows = PDFContentStructureTypesHelper::getArtifactRows();
    for (size_t i = PDFContentStructureTypesHelper::ARTIFACT_TYPE_COUNT; i < rows.size(); ++i)
    {
        result.emplace_back(rows[i].name);
    }
    return result;
}

QString PDFContentStructureTypes::getArtifactText(const QByteArray& name)
{
    if (name.isEmpty())
    {
        return tr("None");
    }

    for (const PDFContentStructureTypesHelper::ArtifactRow& row : PDFContentStructureTypesHelper::getArtifactRows())
    {
        if (name == row.name)
        {
            return tr(row.text);
        }
    }
    return QString::fromLatin1(name);
}

}   // namespace pdf
