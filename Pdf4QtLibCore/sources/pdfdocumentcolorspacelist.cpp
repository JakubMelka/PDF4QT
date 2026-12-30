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

#include "pdfdocumentcolorspacelist.h"
#include "pdfcolorspaces.h"
#include "pdfcontenthash.h"
#include "pdfdocument.h"
#include "pdfencoding.h"
#include "pdfexception.h"
#include "pdfexecutionpolicy.h"
#include "pdfobjectutils.h"
#include "pdfoperationcontrol.h"
#include "pdfparser.h"
#include "pdfresourcewalk.h"
#include "pdfstreamfilters.h"
#include "pdfutils.h"

#include <QCryptographicHash>

#include <algorithm>
#include <atomic>
#include <map>
#include <numeric>
#include <set>
#include <tuple>

#include "pdfdbgheap.h"

namespace pdf
{

/// What the contents of one document may take together: many pages of a hostile document share one content of
/// megabytes, each of them reads it. Stepped by all threads of the reading; atomics only.
class PDFColorContentBudget
{
public:
    /// Takes \p size decoded bytes; false = the document has too many of them
    bool takeContent(qint64 size) { return m_contentSize.fetch_add(size, std::memory_order_relaxed) + size <= PDFDocumentColorSpaceList::MAXIMUM_DOCUMENT_CONTENT_SIZE; }

    /// Takes a name kept by a scan; false = the document has too many of them
    bool takeName() { return m_names.fetch_add(1, std::memory_order_relaxed) < PDFDocumentColorSpaceList::MAXIMUM_DOCUMENT_NAMES; }

private:
    std::atomic<qint64> m_contentSize = 0;
    std::atomic<qint64> m_names = 0;
};

/// The operators of one owner of a content, which decide about its colors (ISO 32000-2, Table 73, 8.6.8, 8.5.3.1,
/// 9.4.3). Only names and flags: the names are resolved later by the resources of the owner.
class PDFColorContentScan
{
public:
    /// The current color space of the graphics state: a state below FIRST_NAME is one of the following,
    /// a higher one is a name of spaceNames (an operand of cs, CS)
    static constexpr int INHERITED = 0;         ///< Not set by this content: the initial color or the one of the caller
    static constexpr int DEVICE_GRAY = 1;
    static constexpr int DEVICE_RGB = 2;
    static constexpr int DEVICE_CMYK = 3;
    static constexpr int NOT_COLORED = 4;       ///< The content has only a shape: the color belongs to the space of its pattern (8.7.3.3)
    static constexpr int FIRST_NAME = 5;

    /// A form or an image drawn by Do with the current spaces of the time of the call
    using Invocation = std::tuple<QByteArray, int, int>;

    /// A text shown by a font (its name, empty = not set here) with the current spaces and the rendering mode
    /// without the clipping (0 fills, 1 strokes, 2 both). Only the font says, which of them paint: a Type 3
    /// font runs its glyph descriptions, any other one fills or strokes the outlines (9.3.6)
    using ShownText = std::tuple<QByteArray, int, int, int>;

    std::vector<bool> paintedStates = std::vector<bool>(FIRST_NAME, false);    ///< Something is painted with the state
    std::vector<QByteArray> spaceNames;     ///< The names of the states from FIRST_NAME
    std::set<Invocation> invocations;       ///< XObjects of Do: the name, the state of filling, the state of stroking
    std::set<ShownText> texts;              ///< The visible texts
    std::set<QByteArray> shadings;          ///< Names of sh
    std::set<QByteArray> patterns;          ///< Names of scn, SCN
    std::set<QByteArray> states;            ///< Names of gs
    std::vector<PDFObject> inlineSpaces;    ///< Color spaces of the inline images
    bool isInheritedFillPainted = false;    ///< Something is filled with the inherited color
    bool isInheritedStrokePainted = false;
    bool isReadable = true;                 ///< The content was decoded (otherwise everything of the resources counts)
    bool isLimitReached = false;

    /// Begins a content: the graphics state of its beginning
    /// \param isColored false = the content has no color of its own (an uncolored tiling pattern, 8.7.3.3)
    void begin(bool isColored);

    /// Reads the operators of the next stream of the content (a page can have more of them, 7.8.2; the graphics state
    /// goes on). As the renderer: what is no token is skipped, the operators behind it are read
    /// \param content The decoded stream
    void scan(const QByteArray& content, PDFColorContentBudget* budget, const PDFOperationControl* control);

private:
    enum class Operator
    {
        Save, Restore, FillSpace, StrokeSpace, FillPattern, StrokePattern, FillGray, StrokeGray, FillRGB, StrokeRGB, FillCMYK, StrokeCMYK,
        Fill, Stroke, FillStroke, ShowText, TextMode, Draw, Shading, GraphicsState, Font, InlineImage, Uncolored
    };

    struct State
    {
        int fill = INHERITED;
        int stroke = INHERITED;
        int textMode = 0;
        QByteArray font;
    };

    /// What the dictionary of an inline image says
    struct InlineImage
    {
        PDFObject colorSpace;           ///< With the abbreviations written out
        bool isMask = false;
        std::vector<qint64> lengths;    ///< The lengths its data may have (the entry Length, the size of the picture)
    };

    static const QHash<QByteArray, Operator>& getOperators();

    /// The next token; what is no token gives an empty command and is skipped up to the next delimiter
    /// (PDFPageContentProcessor::processContentData)
    static PDFLexicalAnalyzer::Token fetch(PDFLexicalAnalyzer* analyzer, const QByteArray& content);

    /// Has the owner room for one more name? (else the limit is said)
    bool takeName(size_t count, PDFColorContentBudget* budget);

    /// The state of the name of cs, CS
    int getState(const QByteArray& name, PDFColorContentBudget* budget);

    /// Adds a name, at most MAXIMUM_CONTENT_NAMES of them
    void addName(std::set<QByteArray>* names, const QByteArray& name, PDFColorContentBudget* budget);

    void paint(int state, bool isFill);
    void showText(PDFColorContentBudget* budget);

    /// Reads an inline image behind BI and gives the position behind its EI, -1 = it is none
    qsizetype readInlineImage(PDFLexicalAnalyzer* analyzer, const QByteArray& content, PDFColorContentBudget* budget);

    /// Reads the dictionary of an inline image
    static void readInlineImageDictionary(const QByteArray& dictionary, InlineImage* image);

    /// The position behind EI of the image, -1 = it has none
    qsizetype findImageEnd(const QByteArray& content, qsizetype dataStart, const std::vector<qint64>& lengths);

    static bool isSpace(char character) { return character == '\0' || character == ' ' || (character >= '\t' && character <= '\r' && character != '\v'); }

    /// The operator EI is at the position: a white space or the end is behind it
    static bool isImageEnd(const QByteArray& content, qsizetype position);

    std::map<QByteArray, int> m_stateOfName;
    State m_state;
    std::vector<State> m_stack;
    qint64 m_droppedStates = 0;
    ShownText m_lastText;                   ///< The text of the last operator (a page shows thousands of them by one font)
    bool m_isColored = true;
    bool m_isImageEndMissing = false;       ///< No EI, which stands alone, is in the rest of the stream
};

const QHash<QByteArray, PDFColorContentScan::Operator>& PDFColorContentScan::getOperators()
{
    static const QHash<QByteArray, Operator> operators = {
        { "q", Operator::Save }, { "Q", Operator::Restore },
        { "cs", Operator::FillSpace }, { "CS", Operator::StrokeSpace }, { "scn", Operator::FillPattern }, { "SCN", Operator::StrokePattern },
        { "g", Operator::FillGray }, { "G", Operator::StrokeGray }, { "rg", Operator::FillRGB }, { "RG", Operator::StrokeRGB }, { "k", Operator::FillCMYK }, { "K", Operator::StrokeCMYK },
        { "f", Operator::Fill }, { "F", Operator::Fill }, { "f*", Operator::Fill }, { "S", Operator::Stroke }, { "s", Operator::Stroke },
        { "B", Operator::FillStroke }, { "B*", Operator::FillStroke }, { "b", Operator::FillStroke }, { "b*", Operator::FillStroke },
        { "Tj", Operator::ShowText }, { "TJ", Operator::ShowText }, { "'", Operator::ShowText }, { "\"", Operator::ShowText }, { "Tr", Operator::TextMode },
        { "Do", Operator::Draw }, { "sh", Operator::Shading }, { "gs", Operator::GraphicsState }, { "Tf", Operator::Font }, { "BI", Operator::InlineImage }, { "d1", Operator::Uncolored }
    };
    return operators;
}

PDFLexicalAnalyzer::Token PDFColorContentScan::fetch(PDFLexicalAnalyzer* analyzer, const QByteArray& content)
{
    const PDFInteger start = analyzer->pos();
    try
    {
        return analyzer->fetch();
    }
    catch (const PDFException&)
    {
        PDFInteger position = analyzer->pos();
        while (position < content.size() && PDFLexicalAnalyzer::isRegular(content.at(position)))
        {
            ++position;
        }
        if (position == start && position < content.size())
        {
            ++position;
        }
        analyzer->seek(position);
        return PDFLexicalAnalyzer::Token(PDFLexicalAnalyzer::TokenType::Command, QByteArray());
    }
}

bool PDFColorContentScan::takeName(size_t count, PDFColorContentBudget* budget)
{
    const bool isTaken = count < PDFDocumentColorSpaceList::MAXIMUM_CONTENT_NAMES && budget->takeName();
    isLimitReached = isLimitReached || !isTaken;
    return isTaken;
}

int PDFColorContentScan::getState(const QByteArray& name, PDFColorContentBudget* budget)
{
    auto it = m_stateOfName.find(name);
    if (it != m_stateOfName.cend())
    {
        return it->second;
    }
    if (!takeName(spaceNames.size(), budget))
    {
        return INHERITED;
    }

    const int state = int(paintedStates.size());

    // The name may refer to the data of the content: a copy
    const QByteArray ownName(name.constData(), name.size());
    m_stateOfName.emplace(ownName, state);
    spaceNames.push_back(ownName);
    paintedStates.push_back(false);
    return state;
}

void PDFColorContentScan::addName(std::set<QByteArray>* names, const QByteArray& name, PDFColorContentBudget* budget)
{
    if (!name.isEmpty() && names->count(name) == 0 && takeName(names->size(), budget))
    {
        names->insert(QByteArray(name.constData(), name.size()));
    }
}

void PDFColorContentScan::paint(int state, bool isFill)
{
    if (state == INHERITED)
    {
        (isFill ? isInheritedFillPainted : isInheritedStrokePainted) = true;
        return;
    }
    paintedStates[size_t(state)] = true;
}

void PDFColorContentScan::showText(PDFColorContentBudget* budget)
{
    // 9.3.6, Table 104: 0, 4 fill, 1, 5 stroke, 2, 6 both; 3 is invisible, 7 only clips
    const int mode = m_state.textMode % 4;
    if (mode == 3)
    {
        return;
    }

    ShownText text(m_state.font, m_state.fill, m_state.stroke, mode);
    if (text != m_lastText || texts.empty())
    {
        if (texts.count(text) == 0 && takeName(texts.size(), budget))
        {
            texts.insert(text);
        }
        m_lastText = std::move(text);
    }
}

void PDFColorContentScan::begin(bool isColored)
{
    m_state = State();
    m_state.fill = isColored ? INHERITED : NOT_COLORED;
    m_state.stroke = m_state.fill;
    m_stack.clear();
    m_droppedStates = 0;
    m_isColored = isColored;
}

void PDFColorContentScan::scan(const QByteArray& content, PDFColorContentBudget* budget, const PDFOperationControl* control)
{
    using TokenType = PDFLexicalAnalyzer::TokenType;

    // A content without Q of a hostile document is not kept whole on the stack
    constexpr size_t MAXIMUM_STACK = 65536;

    const QHash<QByteArray, Operator>& operators = getOperators();
    QByteArray lastName;
    qint64 lastNumber = 0;
    qint64 tokens = 0;
    m_isImageEndMissing = false;

    PDFLexicalAnalyzer analyzer(content.constData(), content.constData() + content.size());
    analyzer.setNamesAndCommandsReferenceInput();
    while (true)
    {
        if ((++tokens % 4096) == 0 && PDFOperationControl::isOperationCanceled(control))
        {
            return;
        }

        const PDFLexicalAnalyzer::Token token = fetch(&analyzer, content);
        if (token.type == TokenType::EndOfFile)
        {
            return;
        }
        if (token.type == TokenType::Name)
        {
            lastName = token.data.toByteArray();
            continue;
        }
        if (token.type == TokenType::Integer || token.type == TokenType::Real)
        {
            lastNumber = qint64(qBound(-1.0, token.data.toDouble(), 100.0));
            continue;
        }
        if (token.type != TokenType::Command)
        {
            continue;
        }

        auto it = operators.constFind(token.data.toByteArray());
        if (it == operators.cend())
        {
            lastName.clear();
            continue;
        }

        const Operator operation = it.value();
        if (!m_isColored && operation >= Operator::FillSpace && operation <= Operator::StrokeCMYK)
        {
            // 8.7.3.3; 9.6.4, Table 111: a content, which has only a shape, sets no color
            lastName.clear();
            continue;
        }

        switch (operation)
        {
            case Operator::Save:
                if (m_stack.size() < MAXIMUM_STACK)
                {
                    m_stack.push_back(m_state);
                }
                else
                {
                    ++m_droppedStates;
                }
                break;

            case Operator::Restore:
                if (m_droppedStates > 0)
                {
                    --m_droppedStates;
                }
                else if (!m_stack.empty())
                {
                    m_state = m_stack.back();
                    m_stack.pop_back();
                }
                break;

            case Operator::FillSpace:
                m_state.fill = lastName.isEmpty() ? m_state.fill : getState(lastName, budget);
                break;
            case Operator::StrokeSpace:
                m_state.stroke = lastName.isEmpty() ? m_state.stroke : getState(lastName, budget);
                break;
            case Operator::FillPattern:
            case Operator::StrokePattern:
                addName(&patterns, lastName, budget);
                break;
            case Operator::FillGray:
                m_state.fill = DEVICE_GRAY;
                break;
            case Operator::StrokeGray:
                m_state.stroke = DEVICE_GRAY;
                break;
            case Operator::FillRGB:
                m_state.fill = DEVICE_RGB;
                break;
            case Operator::StrokeRGB:
                m_state.stroke = DEVICE_RGB;
                break;
            case Operator::FillCMYK:
                m_state.fill = DEVICE_CMYK;
                break;
            case Operator::StrokeCMYK:
                m_state.stroke = DEVICE_CMYK;
                break;

            case Operator::Fill:
                paint(m_state.fill, true);
                break;
            case Operator::Stroke:
                paint(m_state.stroke, false);
                break;
            case Operator::FillStroke:
                paint(m_state.fill, true);
                paint(m_state.stroke, false);
                break;

            case Operator::TextMode:
                m_state.textMode = int(qBound(qint64(0), lastNumber, qint64(7)));
                break;
            case Operator::ShowText:
                showText(budget);
                break;

            case Operator::Draw:
            {
                const Invocation invocation(lastName, m_state.fill, m_state.stroke);
                if (!lastName.isEmpty() && invocations.count(invocation) == 0 && takeName(invocations.size(), budget))
                {
                    invocations.emplace(QByteArray(lastName.constData(), lastName.size()), m_state.fill, m_state.stroke);
                }
                break;
            }

            case Operator::Shading:
                if (m_isColored)
                {
                    addName(&shadings, lastName, budget);
                }
                break;
            case Operator::GraphicsState:
                addName(&states, lastName, budget);
                break;
            case Operator::Font:
                m_state.font = QByteArray(lastName.constData(), lastName.size());
                break;

            case Operator::Uncolored:
                // 9.6.4, Table 111: a glyph of d1 has only a shape, it is painted with the color of the text
                m_isColored = false;
                break;

            case Operator::InlineImage:
            {
                // Without an end it is no image: as the renderer, the operators behind BI are read
                const PDFInteger start = analyzer.pos();
                const qsizetype end = readInlineImage(&analyzer, content, budget);
                analyzer.seek(end >= 0 ? PDFInteger(end) : start);
                break;
            }
        }
        lastName.clear();
    }
}

bool PDFColorContentScan::isImageEnd(const QByteArray& content, qsizetype position)
{
    return position >= 0 && position + 2 <= content.size() && content[position] == 'E' && content[position + 1] == 'I' && (position + 2 == content.size() || isSpace(content[position + 2]));
}

qsizetype PDFColorContentScan::readInlineImage(PDFLexicalAnalyzer* analyzer, const QByteArray& content, PDFColorContentBudget* budget)
{
    const qsizetype dictionaryStart = qsizetype(analyzer->pos());
    qsizetype dataStart = -1;
    while (dataStart < 0)
    {
        const PDFLexicalAnalyzer::Token part = fetch(analyzer, content);
        const QByteArray command = part.type == PDFLexicalAnalyzer::TokenType::Command ? part.data.toByteArray() : QByteArray();
        if (part.type == PDFLexicalAnalyzer::TokenType::EndOfFile || command == "BI")
        {
            return -1;
        }
        if (command == "ID")
        {
            dataStart = qsizetype(analyzer->pos());
        }
    }

    InlineImage image;
    readInlineImageDictionary(QByteArray::fromRawData(content.constData() + dictionaryStart, dataStart - 2 - dictionaryStart), &image);
    const qsizetype end = findImageEnd(content, dataStart, image.lengths);
    if (end < 0)
    {
        return -1;
    }

    if (image.isMask)
    {
        // A stencil mask is painted by the current color of filling (8.9.6.2)
        paint(m_state.fill, true);
    }
    else if (!image.colorSpace.isNull() && m_isColored)
    {
        // A name (most of them are the same) is kept once
        constexpr size_t MAXIMUM_COMPARED = 64;
        const PDFObject& colorSpace = image.colorSpace;
        const bool isKnown = colorSpace.isName() && inlineSpaces.size() <= MAXIMUM_COMPARED && std::find(inlineSpaces.cbegin(), inlineSpaces.cend(), colorSpace) != inlineSpaces.cend();
        if (!isKnown && takeName(inlineSpaces.size(), budget))
        {
            inlineSpaces.push_back(colorSpace);
        }
    }
    return end;
}

qsizetype PDFColorContentScan::findImageEnd(const QByteArray& content, qsizetype dataStart, const std::vector<qint64>& lengths)
{
    // 8.9.7: one white space is behind ID, the data follow, then EI. The length of the data is right, when EI is
    // behind them (with a line end or without it)
    for (const qint64 length : lengths)
    {
        if (length < 0 || length >= qint64(content.size()) - dataStart)
        {
            continue;
        }

        qsizetype position = dataStart + 1 + qsizetype(length);
        for (int i = 0; i < 3 && position < content.size() && isSpace(content[position]); ++i)
        {
            ++position;
        }
        if (isImageEnd(content, position))
        {
            return position + 2;
        }
    }

    // The length is not known (a filter): the first EI, which stands alone. A search without a success goes to the end
    // of the content - it is not repeated for every other BI of a damaged one
    for (qsizetype position = m_isImageEndMissing ? qsizetype(-1) : content.indexOf("EI", dataStart); position >= 0; position = content.indexOf("EI", position + 2))
    {
        if (isImageEnd(content, position) && (isSpace(content[position - 1]) || content[position - 1] == '>'))
        {
            return position + 2;
        }
    }
    m_isImageEndMissing = true;
    return -1;
}

void PDFColorContentScan::readInlineImageDictionary(const QByteArray& dictionary, InlineImage* image)
{
    bool isFiltered = false;
    PDFInteger width = 0;
    PDFInteger height = 0;
    PDFInteger bitsPerComponent = 8;
    try
    {
        PDFLexicalAnalyzer analyzer(dictionary.constData(), dictionary.constData() + dictionary.size());
        PDFParser parser([&analyzer] { return analyzer.fetch(); });
        while (parser.lookahead().type != PDFLexicalAnalyzer::TokenType::EndOfFile)
        {
            const PDFObject key = parser.getObject();
            const PDFObject value = parser.getObject();
            const QByteArray name = key.isName() ? key.getString() : QByteArray();

            // 8.9.7, Table 91: the abbreviations of the keys
            if (name == "CS" || name == "ColorSpace")
            {
                image->colorSpace = value;
            }
            else if (name == "IM" || name == "ImageMask")
            {
                image->isMask = value.isBool() && value.getBool();
            }
            else if ((name == "L" || name == "Length") && value.isInt())
            {
                // PDF 2.0: the length of the data
                image->lengths.insert(image->lengths.begin(), value.getInteger());
            }
            else if (name == "F" || name == "Filter")
            {
                isFiltered = !value.isNull() && !(value.isArray() && value.getArray()->getCount() == 0);
            }
            else if ((name == "W" || name == "Width") && value.isInt())
            {
                width = value.getInteger();
            }
            else if ((name == "H" || name == "Height") && value.isInt())
            {
                height = value.getInteger();
            }
            else if ((name == "BPC" || name == "BitsPerComponent") && value.isInt())
            {
                bitsPerComponent = value.getInteger();
            }
        }
    }
    catch (const PDFException&)
    {
        // A damaged dictionary: what was read
    }

    PDFInteger componentCount = 0;
    if (image->isMask)
    {
        componentCount = 1;
        bitsPerComponent = 1;
    }
    else if (!image->colorSpace.isNull())
    {
        PDFObject& colorSpace = image->colorSpace;

        // Table 92: the abbreviations of the names of the color spaces
        static const std::pair<const char*, const char*> abbreviations[] = { { "G", "DeviceGray" }, { "RGB", "DeviceRGB" }, { "CMYK", "DeviceCMYK" }, { "I", "Indexed" } };
        auto expand = [](const PDFObject& object)
        {
            for (const auto& abbreviation : abbreviations)
            {
                if (object.isName() && object.getString() == abbreviation.first)
                {
                    return PDFObject::createName(QByteArray(abbreviation.second));
                }
            }
            return object;
        };

        if (colorSpace.isArray())
        {
            PDFArrayBuilder builder;
            for (size_t i = 0; i < colorSpace.getArray()->getCount(); ++i)
            {
                builder.appendItem(i < 2 ? expand(colorSpace.getArray()->getItem(i)) : colorSpace.getArray()->getItem(i));
            }
            colorSpace = PDFObject::createArray(std::move(builder));
            componentCount = 1;
        }
        else
        {
            colorSpace = expand(colorSpace);
            const QByteArray name = colorSpace.isName() ? colorSpace.getString() : QByteArray();
            componentCount = name == "DeviceGray" ? 1 : (name == "DeviceRGB" ? 3 : (name == "DeviceCMYK" ? 4 : 0));
        }
    }

    // The data have the length of the picture, when they are not encoded
    constexpr PDFInteger MAXIMUM_SIDE = 65536;
    if (!isFiltered && componentCount > 0 && width > 0 && height > 0 && width <= MAXIMUM_SIDE && height <= MAXIMUM_SIDE && bitsPerComponent > 0 && bitsPerComponent <= 16)
    {
        image->lengths.push_back((width * componentCount * bitsPerComponent + 7) / 8 * height);
    }
}

/// One reading of the color spaces of a document
class PDFDocumentColorSpaceReader
{
public:
    explicit PDFDocumentColorSpaceReader(const PDFDocument* document, const PDFOperationControl* control) :
        m_document(document),
        m_control(control)
    {

    }

    /// Reads the color spaces of the pages
    PDFDocumentColorSpaceList read(const std::vector<PDFInteger>& pageIndices);

private:
    using Space = PDFDocumentColorSpace;
    using Kind = PDFDocumentColorSpaceKind;
    using Scan = PDFColorContentScan;

    /// An owner of resources with what it uses
    struct Node
    {
        const PDFDictionary* resources = nullptr;       ///< Its resources, or the ones of its caller, when it has none (7.8.3)
        std::map<int, quint32> uses;                    ///< The spaces used by it (Space::Use)
        std::vector<size_t> children;                   ///< The owners, which its content draws
        bool isInheritedFill = false;                   ///< It paints (also by its forms) with the color of its caller
        bool isInheritedStroke = false;
    };

    /// A form drawn by a content: the current spaces at that time
    struct Call
    {
        size_t caller = 0;
        int fill = Scan::INHERITED;
        int stroke = Scan::INHERITED;
    };

    bool isCanceled() const { return PDFOperationControl::isOperationCanceled(m_control); }

    const PDFDictionary* getResources(const PDFDictionary* resources, const char* category) const { return resources ? m_document->getDictionaryFromObject(resources->get(category)) : nullptr; }
    static PDFObject get(const PDFDictionary* dictionary, const QByteArray& name) { return dictionary ? dictionary->get(name) : PDFObject(); }
    bool isName(const PDFObject& object, const char* name) const;

    // The contents
    Scan scanNode(const PDFResourceWalkNode& node);

    /// Decodes a stream of the content and reads its operators at once (its data are not kept)
    /// \param size The decoded bytes of the owner so far
    void addContent(const PDFObject& object, qint64* size, Scan* scan);

    // The color spaces
    int readSpace(const PDFObject& object, const PDFDictionary* spaces, int depth);
    int createSpace(const PDFObject& object, const PDFDictionary* spaces);
    int addDevice(Kind kind);
    int add(Space space, const QByteArray& key, const PDFAbstractColorSpace* source);
    void describe(const PDFAbstractColorSpace* colorSpace, const PDFObject& source, Space* space, QByteArray* key, int depth);
    void setColors(const PDFAbstractColorSpace* colorSpace, Space* space);
    QColor getTintColor(const PDFAbstractColorSpace* colorSpace, const PDFColor& tint);
    int readImage(const PDFStream* image, const PDFDictionary* spaces);
    int readShading(const PDFObject& object, const PDFDictionary* spaces);
    int readJpeg2000(const QByteArray& data);
    QByteArray getHash(const PDFObject& object, int depth);
    static QString getName(const QByteArray& name);

    // The uses
    void resolveNode(size_t index);
    void addUse(size_t node, int space, quint32 use);
    void addPaintedState(size_t node, int state);
    void addChild(size_t node, const PDFDictionary* object);
    void resolveInheritedColors();
    void readOutputIntents();
    void addOutputIntent(const PDFOutputIntent& intent, PDFInteger pageIndex);
    void addResourceOnlySpaces();

    /// Many owners, which share one large dictionary, count each of its entries: false = there are too many of them
    bool takeResourceEntries(size_t count);

    /// Adds the pages and the uses of the nodes to the spaces: from every page over the edges, each owner once per page
    void collectPages(const std::vector<std::map<int, quint32>>& uses, const std::vector<const std::vector<size_t>*>& children);

    const PDFDocument* m_document;
    const PDFOperationControl* m_control;
    PDFResourceWalkResult m_walk;
    PDFColorContentBudget m_budget;
    qint64 m_resourceEntries = 0;                           ///< Entries of shared resources counted for their owners (takeResourceEntries)
    std::vector<Scan> m_scans;
    std::vector<Node> m_nodes;
    std::vector<std::vector<Call>> m_calls;                 ///< Who draws each form
    std::map<const PDFDictionary*, size_t> m_nodeOfObject;  ///< The owners by the dictionary of their object
    PDFDocumentColorSpaceList m_list;

    std::map<QByteArray, int> m_spaceOfKey;                                         ///< The spaces by their content
    std::map<PDFObjectReference, int> m_spaceOfReference;
    std::map<std::pair<const PDFArray*, const PDFDictionary*>, int> m_spaceOfArray; ///< The direct spaces by their address in the document (or in a scan)
    std::map<PDFObjectReference, QByteArray> m_hashes;                              ///< Hashes of the content of the objects (tint functions)
    std::map<QByteArray, PDFICCProfileInfo> m_profiles;                             ///< The profiles by their checksums
    PDFICCProfileCache m_profileCache;
    std::unique_ptr<PDFCMSManager> m_cmsManager;                                    ///< Made for the first color of a colorant
    PDFCMSPointer m_cms;
};

bool PDFDocumentColorSpaceReader::isName(const PDFObject& object, const char* name) const
{
    const PDFObject& dereferenced = m_document->getObject(object);
    return dereferenced.isName() && dereferenced.getString() == name;
}

QString PDFDocumentColorSpaceReader::getName(const QByteArray& name)
{
    // A name of a hostile document can have megabytes
    constexpr qsizetype MAXIMUM_NAME = 512;
    return PDFEncoding::convertTextString(name.left(MAXIMUM_NAME));
}

// ---------------------------------------------------------------- contents

void PDFDocumentColorSpaceReader::addContent(const PDFObject& object, qint64* size, Scan* scan)
{
    const PDFObject& stream = m_document->getObject(object);
    if (!stream.isStream())
    {
        return;
    }

    const PDFObjectStorage& storage = m_document->getStorage();
    const qint64 room = PDFDocumentColorSpaceList::MAXIMUM_CONTENT_SIZE - *size;
    if (room > 0)
    {
        const PDFLimitedStreamDecoder::Result result = PDFLimitedStreamDecoder::decode(stream.getStream(), [&storage](const PDFObject& item) -> const PDFObject& { return storage.getObject(item); },
                                                                                        storage.getSecurityHandler(), room, m_control);
        if (result.status == PDFLimitedStreamDecoder::Status::Decoded && m_budget.takeContent(result.data.size()))
        {
            // 7.8.2: the streams of a page are divided between their tokens, the graphics state goes on
            *size += result.data.size();
            scan->scan(result.data, &m_budget, m_control);
            return;
        }

        // The work of a failure counts, too: an array of a million references to one damaged stream ends
        *size += result.status == PDFLimitedStreamDecoder::Status::LimitExceeded ? room : qint64(stream.getStream()->getContent()->size()) + 1;
    }

    // The other streams of the page are read all the same, as the renderer does
    scan->isReadable = false;
    scan->isLimitReached = true;
}

PDFDocumentColorSpaceReader::Scan PDFDocumentColorSpaceReader::scanNode(const PDFResourceWalkNode& node)
{
    Scan scan;
    const PDFDictionary* dictionary = m_document->getDictionaryFromObject(node.object);
    if (!dictionary || isCanceled())
    {
        return scan;
    }

    qint64 size = 0;
    switch (node.kind)
    {
        case PDFResourceOwnerKind::Page:
        {
            scan.begin(true);
            const PDFObject& contents = m_document->getObject(dictionary->get("Contents"));
            if (contents.isArray())
            {
                for (size_t i = 0; i < contents.getArray()->getCount() && !isCanceled(); ++i)
                {
                    addContent(contents.getArray()->getItem(i), &size, &scan);
                }
            }
            else
            {
                addContent(contents, &size, &scan);
            }
            break;
        }

        case PDFResourceOwnerKind::Form:
        case PDFResourceOwnerKind::AppearanceStream:
        case PDFResourceOwnerKind::SoftMaskGroup:
        case PDFResourceOwnerKind::Pattern:
        {
            // 8.7.3.3: an uncolored tiling pattern (/PaintType 2) has only a shape
            const PDFObject& paintType = m_document->getObject(dictionary->get("PaintType"));
            scan.begin(node.kind != PDFResourceOwnerKind::Pattern || !paintType.isInt() || paintType.getInteger() != 2);
            addContent(node.object, &size, &scan);
            break;
        }

        case PDFResourceOwnerKind::Type3Font:
        {
            // 9.6.4: the descriptions of the glyphs, each one a content of its own
            const PDFDictionary* glyphs = m_document->getDictionaryFromObject(dictionary->get("CharProcs"));
            for (size_t i = 0; glyphs && i < glyphs->getCount() && !isCanceled(); ++i)
            {
                scan.begin(true);
                addContent(glyphs->getValue(i), &size, &scan);
            }
            break;
        }
    }
    return scan;
}

// ---------------------------------------------------------------- color spaces

QByteArray PDFDocumentColorSpaceReader::getHash(const PDFObject& object, int depth)
{
    // The content of an object as a hash; a reference is hashed once, a cycle and a too deep object
    // by its number (two such objects are different then - the list has one row more, nothing worse)
    constexpr int MAXIMUM_HASH_DEPTH = 64;
    QCryptographicHash hash(QCryptographicHash::Md5);
    if (object.isReference())
    {
        const PDFObjectReference reference = object.getReference();
        auto it = m_hashes.find(reference);
        if (it != m_hashes.cend())
        {
            return it->second;
        }

        PDFContentHash::hashReference(hash, reference);
        m_hashes[reference] = hash.result();
        if (depth < MAXIMUM_HASH_DEPTH)
        {
            m_hashes[reference] = getHash(m_document->getObject(object), depth + 1);
        }
        return m_hashes[reference];
    }

    if (depth >= MAXIMUM_HASH_DEPTH)
    {
        hash.addData(QByteArrayView("deep"));
        return hash.result();
    }

    if (object.isArray())
    {
        hash.addData(QByteArrayView("["));
        for (size_t i = 0; i < object.getArray()->getCount(); ++i)
        {
            hash.addData(getHash(object.getArray()->getItem(i), depth + 1));
        }
    }
    else if (object.isDictionary() || object.isStream())
    {
        const PDFDictionary* dictionary = object.isStream() ? object.getStream()->getDictionary() : object.getDictionary();
        std::map<QByteArray, QByteArray> entries;
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const QByteArray key = dictionary->getKey(i).getString();
            if (key != "Length")
            {
                entries[key] = getHash(dictionary->getValue(i), depth + 1);
            }
        }
        hash.addData(QByteArrayView("<"));
        for (const auto& entry : entries)
        {
            PDFContentHash::hashBytes(hash, entry.first);
            hash.addData(entry.second);
        }
        if (object.isStream())
        {
            PDFContentHash::hashBytes(hash, *object.getStream()->getContent());
        }
    }
    else
    {
        PDFContentHash::hashSimpleValue(hash, object);
    }
    return hash.result();
}

int PDFDocumentColorSpaceReader::add(Space space, const QByteArray& key, const PDFAbstractColorSpace* source)
{
    auto it = m_spaceOfKey.find(key);
    if (it != m_spaceOfKey.cend())
    {
        return it->second;
    }
    if (int(m_list.spaces.size()) >= PDFDocumentColorSpaceList::MAXIMUM_COLOR_SPACES)
    {
        m_list.isLimitReached = true;
        return -1;
    }

    if (source)
    {
        setColors(source, &space);
    }
    const int index = int(m_list.spaces.size());
    m_spaceOfKey.emplace(key, index);
    m_list.spaces.push_back(std::move(space));
    return index;
}

int PDFDocumentColorSpaceReader::addDevice(Kind kind)
{
    Space space;
    space.kind = kind;
    space.componentCount = kind == Kind::DeviceGray ? 1 : (kind == Kind::DeviceRGB ? 3 : (kind == Kind::DeviceCMYK ? 4 : 0));
    return add(std::move(space), QByteArray::number(int(kind)), nullptr);
}

QColor PDFDocumentColorSpaceReader::getTintColor(const PDFAbstractColorSpace* colorSpace, const PDFColor& tint)
{
    if (!m_cmsManager)
    {
        // The color management of the inks of the report (PDFDocumentReport::getInks)
        m_cmsManager = std::make_unique<PDFCMSManager>(nullptr);
        m_cmsManager->setDocument(m_document);
        m_cms = m_cmsManager->getCurrentCMS();
    }

    try
    {
        PDFRenderErrorReporterDummy reporter;
        return m_cms ? colorSpace->getColor(tint, m_cms.data(), RenderingIntent::RelativeColorimetric, &reporter) : QColor();
    }
    catch (const PDFException&)
    {
        // A damaged tint transform: the color is not known
        return QColor();
    }
}

void PDFDocumentColorSpaceReader::setColors(const PDFAbstractColorSpace* colorSpace, Space* space)
{
    const PDFAbstractColorSpace* base = nullptr;
    PDFColorSpacePointer basePointer;
    if (const PDFSeparationColorSpace* separation = dynamic_cast<const PDFSeparationColorSpace*>(colorSpace))
    {
        if (!separation->isNone() && !separation->isAll() && !space->colorants.empty())
        {
            space->colorants.front().color = getTintColor(colorSpace, PDFColor(1.0f));
        }
    }
    else if (const PDFDeviceNColorSpace* deviceN = dynamic_cast<const PDFDeviceNColorSpace*>(colorSpace))
    {
        const PDFDeviceNColorSpace::Colorants& colorants = deviceN->getColorants();
        for (size_t i = 0; i < space->colorants.size() && i < colorants.size() && !isCanceled(); ++i)
        {
            if (colorants[i].name != "None" && colorants[i].name != "All")
            {
                PDFColor tint;
                tint.resize(deviceN->getColorComponentCount());
                tint[i] = 1.0f;
                space->colorants[i].color = getTintColor(colorSpace, tint);
            }
        }
    }
    else if (const PDFIndexedColorSpace* indexed = dynamic_cast<const PDFIndexedColorSpace*>(colorSpace))
    {
        basePointer = indexed->getBaseColorSpace();
        base = basePointer.data();
    }
    else if (const PDFPatternColorSpace* pattern = dynamic_cast<const PDFPatternColorSpace*>(colorSpace))
    {
        basePointer = pattern->getUncoloredPatternColorSpace();
        base = basePointer.data();
    }

    // The colorants of an Indexed space of a spot color, or of an uncolored pattern
    if (base && space->base && (!space->base->colorants.empty() || space->base->base))
    {
        std::shared_ptr<Space> colored = std::make_shared<Space>(*space->base);
        setColors(base, colored.get());
        space->base = std::move(colored);
    }
}

void PDFDocumentColorSpaceReader::describe(const PDFAbstractColorSpace* colorSpace, const PDFObject& source, Space* space, QByteArray* key, int depth)
{
    space->componentCount = int(colorSpace->getColorComponentCount());

    // The object of a nested space, when the space is an array of the document
    const PDFObject& sourceObject = m_document->getObject(source);
    const PDFArray* sourceArray = sourceObject.isArray() ? sourceObject.getArray() : nullptr;
    auto getItem = [sourceArray](size_t index) { return sourceArray && index < sourceArray->getCount() ? sourceArray->getItem(index) : PDFObject(); };
    auto describeBase = [this, space, depth](const PDFAbstractColorSpace* base, const PDFObject& baseSource)
    {
        QByteArray baseKey;
        if (base && depth < COLOR_SPACE_MAX_LEVEL_OF_RECURSION)
        {
            std::shared_ptr<Space> baseSpace = std::make_shared<Space>();
            describe(base, baseSource, baseSpace.get(), &baseKey, depth + 1);
            space->base = std::move(baseSpace);
        }
        return baseKey;
    };
    auto setWhitePoint = [space](const PDFColor3& whitePoint) { space->whitePoint = std::array<PDFReal, 3>{ whitePoint[0], whitePoint[1], whitePoint[2] }; };

    QCryptographicHash hash(QCryptographicHash::Md5);
    switch (colorSpace->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::DeviceGray:
            space->kind = Kind::DeviceGray;
            break;
        case PDFAbstractColorSpace::ColorSpace::DeviceRGB:
            space->kind = Kind::DeviceRGB;
            break;
        case PDFAbstractColorSpace::ColorSpace::DeviceCMYK:
            space->kind = Kind::DeviceCMYK;
            break;

        case PDFAbstractColorSpace::ColorSpace::CalGray:
        case PDFAbstractColorSpace::ColorSpace::CalRGB:
        case PDFAbstractColorSpace::ColorSpace::Lab:
        {
            const PDFAbstractColorSpace::ColorSpace type = colorSpace->getColorSpace();
            space->kind = type == PDFAbstractColorSpace::ColorSpace::CalGray ? Kind::CalGray : (type == PDFAbstractColorSpace::ColorSpace::CalRGB ? Kind::CalRGB : Kind::Lab);
            setWhitePoint(static_cast<const PDFXYZColorSpace*>(colorSpace)->getWhitePoint());

            // The dictionary of the space is its content (8.6.5.2 - 8.6.5.4)
            hash.addData(getHash(getItem(1), 0));
            break;
        }

        case PDFAbstractColorSpace::ColorSpace::ICCBased:
        {
            const PDFICCBasedColorSpace* icc = static_cast<const PDFICCBasedColorSpace*>(colorSpace);
            space->kind = Kind::IccBased;
            const QByteArray& checksum = icc->getIccProfileDataChecksum();
            auto it = m_profiles.find(checksum);
            if (it == m_profiles.cend())
            {
                it = m_profiles.emplace(checksum, PDFCMSManager::getICCProfileInfo(icc->getIccProfileData())).first;
            }
            space->profile = it->second;
            hash.addData(checksum);
            for (const PDFColorComponent value : icc->getRange())
            {
                hash.addData(QByteArray::number(double(value)) + ' ');
            }
            break;
        }

        case PDFAbstractColorSpace::ColorSpace::Indexed:
        {
            const PDFIndexedColorSpace* indexed = static_cast<const PDFIndexedColorSpace*>(colorSpace);
            space->kind = Kind::Indexed;
            space->colorCount = indexed->getMaxValue() + 1;
            hash.addData(describeBase(indexed->getBaseColorSpace().data(), getItem(1)));
            PDFContentHash::hashInteger(hash, indexed->getMaxValue());
            PDFContentHash::hashBytes(hash, indexed->getColors());
            break;
        }

        case PDFAbstractColorSpace::ColorSpace::Separation:
        {
            const PDFSeparationColorSpace* separation = static_cast<const PDFSeparationColorSpace*>(colorSpace);
            space->kind = Kind::Separation;
            space->colorants.push_back({ getName(separation->getColorName()), QColor() });
            PDFContentHash::hashBytes(hash, separation->getColorName());
            hash.addData(describeBase(separation->getAlternateColorSpace().data(), getItem(2)));
            hash.addData(getHash(getItem(3), 0));
            break;
        }

        case PDFAbstractColorSpace::ColorSpace::DeviceN:
        {
            const PDFDeviceNColorSpace* deviceN = static_cast<const PDFDeviceNColorSpace*>(colorSpace);
            space->kind = deviceN->getType() == PDFDeviceNColorSpace::Type::NChannel ? Kind::NChannel : Kind::DeviceN;
            for (const PDFDeviceNColorSpace::ColorantInfo& colorant : deviceN->getColorants())
            {
                if (int(space->colorants.size()) < PDFDocumentColorSpaceList::MAXIMUM_COLORANTS)
                {
                    space->colorants.push_back({ getName(colorant.name), QColor() });
                }
                PDFContentHash::hashBytes(hash, colorant.name);
            }
            hash.addData(describeBase(deviceN->getAlternateColorSpace().data(), getItem(2)));
            hash.addData(getHash(getItem(3), 0));
            break;
        }

        case PDFAbstractColorSpace::ColorSpace::Pattern:
        {
            space->kind = Kind::Pattern;
            space->componentCount = 0;
            hash.addData(describeBase(static_cast<const PDFPatternColorSpace*>(colorSpace)->getUncoloredPatternColorSpace().data(), getItem(1)));
            if (!space->base)
            {
                *key = QByteArray::number(int(Kind::Pattern));
                return;
            }
            break;
        }

        case PDFAbstractColorSpace::ColorSpace::Invalid:
            space->kind = Kind::Unknown;
            break;
    }

    // The key of a device space has no hash (addDevice)
    *key = QByteArray::number(int(space->kind));
    if (space->kind != Kind::DeviceGray && space->kind != Kind::DeviceRGB && space->kind != Kind::DeviceCMYK && space->kind != Kind::Unknown)
    {
        *key += ' ' + hash.result().toHex();
    }
}

int PDFDocumentColorSpaceReader::createSpace(const PDFObject& object, const PDFDictionary* spaces)
{
    // Without the resources: a device space inside (an alternate, a base) is then itself, not its default
    // space (8.6.5.6), which has its own row. A space, which needs a name of the resources, is read with them.
    for (const PDFDictionary* dictionary : { static_cast<const PDFDictionary*>(nullptr), spaces })
    {
        try
        {
            const PDFColorSpacePointer colorSpace = PDFAbstractColorSpace::createColorSpace(dictionary, m_document, &m_profileCache, m_document->getObject(object));
            if (colorSpace)
            {
                Space space;
                QByteArray key;
                describe(colorSpace.data(), object, &space, &key, 0);
                return add(std::move(space), key, colorSpace.data());
            }
        }
        catch (const PDFException&)
        {
            // Tried with the resources, else a damaged space
        }
    }
    return addDevice(Kind::Unknown);
}

int PDFDocumentColorSpaceReader::readSpace(const PDFObject& object, const PDFDictionary* spaces, int depth)
{
    if (object.isNull())
    {
        return -1;
    }

    if (object.isReference())
    {
        auto it = m_spaceOfReference.find(object.getReference());
        if (it != m_spaceOfReference.cend())
        {
            return it->second;
        }
    }

    const PDFObject& dereferenced = m_document->getObject(object);
    int result = -1;
    bool isKept = object.isReference();
    if (dereferenced.isName())
    {
        const QByteArray name = dereferenced.getString();
        if (name == COLOR_SPACE_NAME_DEVICE_GRAY)
        {
            result = addDevice(Kind::DeviceGray);
        }
        else if (name == COLOR_SPACE_NAME_DEVICE_RGB)
        {
            result = addDevice(Kind::DeviceRGB);
        }
        else if (name == COLOR_SPACE_NAME_DEVICE_CMYK)
        {
            result = addDevice(Kind::DeviceCMYK);
        }
        else if (name == COLOR_SPACE_NAME_PATTERN)
        {
            result = addDevice(Kind::Pattern);
        }
        else
        {
            // A name of the resources of the owner; a chain of names of a hostile document ends
            constexpr int MAXIMUM_NAMES = 4;
            const PDFObject space = get(spaces, name);
            isKept = false;
            result = !space.isNull() && depth < MAXIMUM_NAMES ? readSpace(space, spaces, depth + 1) : addDevice(Kind::Unknown);
        }
    }
    else if (dereferenced.isArray())
    {
        const PDFArray* array = dereferenced.getArray();
        const std::pair<const PDFArray*, const PDFDictionary*> arrayKey(array, spaces);
        auto it = m_spaceOfArray.find(arrayKey);
        if (it != m_spaceOfArray.cend())
        {
            return it->second;
        }

        // [ /DeviceRGB ] is the space of its name
        result = array->getCount() == 1 && m_document->getObject(array->getItem(0)).isName() ? readSpace(m_document->getObject(array->getItem(0)), spaces, depth + 1) : createSpace(object, spaces);
        m_spaceOfArray.emplace(arrayKey, result);
    }
    else
    {
        result = addDevice(Kind::Unknown);
    }

    if (isKept)
    {
        m_spaceOfReference.emplace(object.getReference(), result);
    }
    return result;
}

int PDFDocumentColorSpaceReader::readJpeg2000(const QByteArray& data)
{
    // 7.4.9: without /ColorSpace the space of the JPEG 2000 data is used. The box "ihdr" has the number of the
    // components (ISO 15444-1, I.5.3.1: the height and the width by 4 bytes, NC by 2), the first box "colr" the
    // space (I.5.3.3: METH 1 = an enumerated one, 2 = an ICC profile); a raw code stream has Csiz of the
    // marker SIZ (A.5.1: 38 bytes behind the marker)
    constexpr qsizetype MAXIMUM_HEADER = 64 * 1024;
    const QByteArray header = QByteArray::fromRawData(data.constData(), qMin(data.size(), MAXIMUM_HEADER));
    auto readNumber = [&header](qsizetype position, int bytes)
    {
        quint32 value = 0;
        for (int i = 0; i < bytes; ++i)
        {
            value = (value << 8) | (position >= 0 && position + i < header.size() ? quint32(quint8(header[position + i])) : 0u);
        }
        return value;
    };

    Space space;
    space.kind = Kind::Jpeg2000;
    if (header.startsWith(QByteArrayView("\xFF\x4F\xFF\x51", 4)))
    {
        space.componentCount = int(readNumber(2 + 2 + 2 + 2 + 32, 2));
    }
    else
    {
        const qsizetype imageHeader = header.indexOf("ihdr");
        const qsizetype colorBox = header.indexOf("colr");
        space.componentCount = imageHeader >= 0 ? int(readNumber(imageHeader + 12, 2)) : 0;
        if (colorBox >= 0)
        {
            const quint32 method = readNumber(colorBox + 4, 1);
            switch (method == 1 ? readNumber(colorBox + 7, 4) : 0u)
            {
                case 12:
                    space.model = QStringLiteral("CMYK");
                    break;
                case 16:
                    space.model = QStringLiteral("sRGB");
                    break;
                case 17:
                    space.model = QStringLiteral("Gray");
                    break;
                case 18:
                    space.model = QStringLiteral("sYCC");
                    break;
                default:
                    space.model = method == 2 ? QStringLiteral("ICC") : QString();
                    break;
            }
        }
    }

    const QByteArray key = QByteArray::number(int(space.kind)) + ' ' + QByteArray::number(space.componentCount) + ' ' + space.model.toLatin1();
    return add(std::move(space), key, nullptr);
}

int PDFDocumentColorSpaceReader::readImage(const PDFStream* image, const PDFDictionary* spaces)
{
    const PDFDictionary* dictionary = image->getDictionary();
    const PDFObject& colorSpace = dictionary->get("ColorSpace");
    if (!colorSpace.isNull())
    {
        return readSpace(colorSpace, spaces, 0);
    }

    const PDFObject& filter = m_document->getObject(dictionary->get("Filter"));
    const size_t filterCount = filter.isArray() ? filter.getArray()->getCount() : 1;
    const bool isJpeg2000 = isName(filter, "JPXDecode") || (filter.isArray() && filterCount > 0 && isName(filter.getArray()->getItem(filterCount - 1), "JPXDecode"));

    // The data behind another filter are not decoded for it: the space is then in the image, whatever it is
    return isJpeg2000 ? readJpeg2000(filterCount == 1 ? *image->getContent() : QByteArray()) : -1;
}

int PDFDocumentColorSpaceReader::readShading(const PDFObject& object, const PDFDictionary* spaces)
{
    // 8.7.4.3, Table 77: /ColorSpace is required
    const PDFDictionary* shading = m_document->getDictionaryFromObject(object);
    return shading ? readSpace(shading->get("ColorSpace"), spaces, 0) : -1;
}

// ---------------------------------------------------------------- uses

void PDFDocumentColorSpaceReader::addUse(size_t node, int space, quint32 use)
{
    if (space >= 0)
    {
        m_nodes[node].uses[space] |= use;
    }
}

void PDFDocumentColorSpaceReader::addPaintedState(size_t node, int state)
{
    switch (state)
    {
        case Scan::INHERITED:
        case Scan::NOT_COLORED:
            break;
        case Scan::DEVICE_GRAY:
            addUse(node, addDevice(Kind::DeviceGray), Space::UseContent);
            break;
        case Scan::DEVICE_RGB:
            addUse(node, addDevice(Kind::DeviceRGB), Space::UseContent);
            break;
        case Scan::DEVICE_CMYK:
            addUse(node, addDevice(Kind::DeviceCMYK), Space::UseContent);
            break;
        default:
        {
            const PDFObject name = PDFObject::createName(m_scans[node].spaceNames[size_t(state - Scan::FIRST_NAME)]);
            addUse(node, readSpace(name, getResources(m_nodes[node].resources, "ColorSpace"), 0), Space::UseContent);
            break;
        }
    }
}

void PDFDocumentColorSpaceReader::addChild(size_t node, const PDFDictionary* object)
{
    auto it = object ? m_nodeOfObject.find(object) : m_nodeOfObject.cend();
    if (it != m_nodeOfObject.cend())
    {
        m_nodes[node].children.push_back(it->second);
    }
}

void PDFDocumentColorSpaceReader::resolveNode(size_t index)
{
    const PDFResourceWalkNode& walkNode = m_walk.nodes[index];
    const Scan& scan = m_scans[index];
    const PDFDictionary* resources = m_nodes[index].resources;
    const PDFDictionary* spaces = getResources(resources, "ColorSpace");
    m_list.isLimitReached = m_list.isLimitReached || scan.isLimitReached;

    // The spaces of the operators
    for (size_t state = Scan::INHERITED + 1; state < scan.paintedStates.size(); ++state)
    {
        if (scan.paintedStates[state])
        {
            addPaintedState(index, int(state));
        }
    }
    m_nodes[index].isInheritedFill = scan.isInheritedFillPainted;
    m_nodes[index].isInheritedStroke = scan.isInheritedStrokePainted;
    for (const PDFObject& space : scan.inlineSpaces)
    {
        addUse(index, readSpace(space, spaces, 0), Space::UseImage);
    }

    // A content, which could not be read: everything of its resources may be used
    auto getNames = [this, resources, &scan](const char* category, const std::set<QByteArray>& used)
    {
        std::set<QByteArray> names = used;
        const PDFDictionary* dictionary = scan.isReadable ? nullptr : getResources(resources, category);
        for (size_t i = 0; dictionary && i < dictionary->getCount() && takeResourceEntries(1) && !isCanceled(); ++i)
        {
            names.insert(dictionary->getKey(i).getString());
        }
        return names;
    };

    if (!scan.isReadable && spaces && takeResourceEntries(spaces->getCount()))
    {
        for (size_t i = 0; i < spaces->getCount() && !isCanceled(); ++i)
        {
            addUse(index, readSpace(spaces->getValue(i), spaces, 0), Space::UseContent);
        }
    }

    // Shadings and patterns
    const PDFDictionary* shadings = getResources(resources, "Shading");
    for (const QByteArray& name : getNames("Shading", scan.shadings))
    {
        addUse(index, readShading(get(shadings, name), spaces), Space::UseShading);
    }

    const PDFDictionary* patterns = getResources(resources, "Pattern");
    for (const QByteArray& name : getNames("Pattern", scan.patterns))
    {
        const PDFDictionary* pattern = m_document->getDictionaryFromObject(get(patterns, name));
        if (!pattern)
        {
            continue;
        }

        const PDFObject& type = m_document->getObject(pattern->get("PatternType"));
        if (type.isInt() && type.getInteger() == 2)
        {
            addUse(index, readShading(pattern->get("Shading"), spaces), Space::UseShading);
        }
        else
        {
            addChild(index, pattern);
        }
    }

    // Soft masks
    const PDFDictionary* states = getResources(resources, "ExtGState");
    for (const QByteArray& name : getNames("ExtGState", scan.states))
    {
        const PDFDictionary* state = m_document->getDictionaryFromObject(get(states, name));
        const PDFDictionary* softMask = state ? m_document->getDictionaryFromObject(state->get("SMask")) : nullptr;
        if (softMask)
        {
            addChild(index, m_document->getDictionaryFromObject(softMask->get("G")));
        }
    }

    // Texts. The glyph descriptions of a Type 3 font are contents of their own, which begin with the current colors
    // (9.6.4), whatever the rendering mode is; the outlines of the other fonts are filled or stroked (9.3.6)
    const PDFDictionary* fonts = getResources(resources, "Font");
    for (const auto& [fontName, fill, stroke, mode] : scan.texts)
    {
        const PDFDictionary* font = m_document->getDictionaryFromObject(get(fonts, fontName));
        if (font && isName(font->get("Subtype"), "Type3"))
        {
            auto it = m_nodeOfObject.find(font);
            if (it != m_nodeOfObject.cend())
            {
                m_nodes[index].children.push_back(it->second);
                m_calls[it->second].push_back({ index, fill, stroke });
            }
            continue;
        }
        if (mode != 1)
        {
            m_nodes[index].isInheritedFill = m_nodes[index].isInheritedFill || fill == Scan::INHERITED;
            addPaintedState(index, fill);
        }
        if (mode != 0)
        {
            m_nodes[index].isInheritedStroke = m_nodes[index].isInheritedStroke || stroke == Scan::INHERITED;
            addPaintedState(index, stroke);
        }
    }
    for (const QByteArray& name : getNames("Font", std::set<QByteArray>()))
    {
        const PDFDictionary* font = m_document->getDictionaryFromObject(get(fonts, name));
        if (font && isName(font->get("Subtype"), "Type3"))
        {
            addChild(index, font);
        }
    }

    // Images and forms
    const PDFDictionary* xobjects = getResources(resources, "XObject");
    std::set<Scan::Invocation> invocations = scan.invocations;
    for (const QByteArray& name : getNames("XObject", std::set<QByteArray>()))
    {
        invocations.emplace(name, Scan::INHERITED, Scan::INHERITED);
    }
    for (const Scan::Invocation& invocation : invocations)
    {
        if (isCanceled())
        {
            return;
        }

        const PDFObject& object = m_document->getObject(get(xobjects, std::get<0>(invocation)));
        if (!object.isStream())
        {
            continue;
        }

        const PDFDictionary* dictionary = object.getStream()->getDictionary();
        if (isName(dictionary->get("Subtype"), "Image"))
        {
            const PDFObject& mask = m_document->getObject(dictionary->get("ImageMask"));
            if (mask.isBool() && mask.getBool())
            {
                // A stencil mask is painted by the current color (8.9.6.2)
                const int state = std::get<1>(invocation);
                m_nodes[index].isInheritedFill = m_nodes[index].isInheritedFill || state == Scan::INHERITED;
                addPaintedState(index, state);
            }
            else
            {
                addUse(index, readImage(object.getStream(), spaces), Space::UseImage);
            }
        }
        else
        {
            auto it = m_nodeOfObject.find(dictionary);
            if (it != m_nodeOfObject.cend())
            {
                m_nodes[index].children.push_back(it->second);
                m_calls[it->second].push_back({ index, std::get<1>(invocation), std::get<2>(invocation) });
            }
        }
    }

    // The appearance streams of the annotations of a page are drawn without its content
    if (walkNode.kind == PDFResourceOwnerKind::Page)
    {
        for (const size_t child : walkNode.children)
        {
            if (child < m_walk.nodes.size() && m_walk.nodes[child].kind == PDFResourceOwnerKind::AppearanceStream)
            {
                m_nodes[index].children.push_back(child);
            }
        }
    }

    // The blending space of a transparency group (11.6.6, Table 145)
    const PDFDictionary* owner = m_document->getDictionaryFromObject(walkNode.object);
    const PDFDictionary* group = owner && walkNode.kind != PDFResourceOwnerKind::Type3Font && walkNode.kind != PDFResourceOwnerKind::Pattern ? m_document->getDictionaryFromObject(owner->get("Group")) : nullptr;
    if (group && isName(group->get("S"), "Transparency"))
    {
        addUse(index, readSpace(group->get("CS"), spaces, 0), Space::UseTransparencyGroup);
    }

    // The default spaces of the device spaces (8.6.5.6)
    const std::pair<const char*, Space::Use> defaults[] = { { COLOR_SPACE_NAME_DEFAULT_GRAY, Space::UseDefaultGray }, { COLOR_SPACE_NAME_DEFAULT_RGB, Space::UseDefaultRGB }, { COLOR_SPACE_NAME_DEFAULT_CMYK, Space::UseDefaultCMYK } };
    for (const auto& item : defaults)
    {
        if (spaces && spaces->hasKey(item.first))
        {
            addUse(index, readSpace(spaces->get(item.first), nullptr, 0), item.second);
        }
    }
}

void PDFDocumentColorSpaceReader::resolveInheritedColors()
{
    // A form, which paints with the color of its caller (8.10.1: the graphics state is the one of the time of
    // Do): the space is used by the caller; a caller without its own color asks its callers
    for (const bool isFill : { true, false })
    {
        std::vector<size_t> queue;
        for (size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (isFill ? m_nodes[i].isInheritedFill : m_nodes[i].isInheritedStroke)
            {
                queue.push_back(i);
            }
        }

        for (size_t queueIndex = 0; queueIndex < queue.size() && !isCanceled(); ++queueIndex)
        {
            const size_t index = queue[queueIndex];
            for (const Call& call : m_calls[index])
            {
                const int state = isFill ? call.fill : call.stroke;
                if (state != Scan::INHERITED)
                {
                    addPaintedState(call.caller, state);
                    continue;
                }

                bool& isInherited = isFill ? m_nodes[call.caller].isInheritedFill : m_nodes[call.caller].isInheritedStroke;
                if (!isInherited)
                {
                    isInherited = true;
                    queue.push_back(call.caller);
                }
            }
        }
    }

    // The initial color is black of DeviceGray (8.4.2, Table 51) for a page, an appearance stream (12.5.5), a
    // colored pattern (8.7.3.1: the state of the beginning of its parent content) and the group of a soft mask.
    // A form and a glyph of a Type 3 font have the color of their callers.
    for (size_t i = 0; i < m_nodes.size(); ++i)
    {
        const PDFResourceOwnerKind kind = m_walk.nodes[i].kind;
        const bool isInitial = kind == PDFResourceOwnerKind::Page || kind == PDFResourceOwnerKind::AppearanceStream || kind == PDFResourceOwnerKind::Pattern || kind == PDFResourceOwnerKind::SoftMaskGroup;
        if (isInitial && (m_nodes[i].isInheritedFill || m_nodes[i].isInheritedStroke))
        {
            addUse(i, addDevice(Kind::DeviceGray), Space::UseContent);
        }
    }
}

void PDFDocumentColorSpaceReader::collectPages(const std::vector<std::map<int, quint32>>& uses, const std::vector<const std::vector<size_t>*>& children)
{
    // As the fonts of the report (PDFDocumentReport::getFonts): one walk forward from each page, the work has
    // the budget of the nodes of a walk
    std::vector<size_t> nodeStamp(m_nodes.size(), SIZE_MAX);
    std::vector<size_t> spaceStamp(m_list.spaces.size(), SIZE_MAX);
    std::vector<size_t> queue;
    qint64 steps = 0;
    for (size_t pageItem = 0; pageItem < m_walk.pages.size(); ++pageItem)
    {
        const PDFInteger pageIndex = m_walk.pages[pageItem].first;
        const size_t pageNode = m_walk.pages[pageItem].second;
        if (pageNode >= m_nodes.size())
        {
            continue;
        }

        queue.assign(1, pageNode);
        nodeStamp[pageNode] = pageItem;
        for (size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
        {
            const size_t node = queue[queueIndex];
            steps += 1 + qint64(uses[node].size());
            if (steps > PDFObjectWalk::DEFAULT_MAXIMUM_NODES)
            {
                m_list.isLimitReached = true;
                return;
            }
            if ((queueIndex % 4096) == 0 && isCanceled())
            {
                return;
            }

            for (const auto& [space, use] : uses[node])
            {
                PDFDocumentColorSpace& item = m_list.spaces[size_t(space)];
                item.uses |= use;
                if (spaceStamp[size_t(space)] != pageItem)
                {
                    spaceStamp[size_t(space)] = pageItem;
                    item.pageIndices.push_back(pageIndex);
                }
            }
            for (const size_t child : *children[node])
            {
                if (child < m_nodes.size() && nodeStamp[child] != pageItem)
                {
                    nodeStamp[child] = pageItem;
                    queue.push_back(child);
                }
            }
        }
    }
}

bool PDFDocumentColorSpaceReader::takeResourceEntries(size_t count)
{
    m_resourceEntries += qint64(count);
    const bool isTaken = m_resourceEntries <= PDFDocumentColorSpaceList::MAXIMUM_RESOURCE_ENTRIES;
    m_list.isLimitReached = m_list.isLimitReached || !isTaken;
    return isTaken;
}

void PDFDocumentColorSpaceReader::addResourceOnlySpaces()
{
    // The spaces, which stand in some resources and nothing drawn uses them: each dictionary once
    using DictionaryKey = std::pair<const PDFDictionary*, const PDFDictionary*>;
    std::map<DictionaryKey, std::set<int>> spacesOfDictionary;
    std::vector<std::map<int, quint32>> uses(m_nodes.size());
    bool isFound = false;
    for (size_t i = 0; i < m_nodes.size() && !isCanceled(); ++i)
    {
        const PDFDictionary* resources = m_nodes[i].resources;
        const PDFDictionary* spaces = getResources(resources, "ColorSpace");
        for (const char* category : { "ColorSpace", "XObject", "Shading", "Pattern" })
        {
            const PDFDictionary* dictionary = getResources(resources, category);
            if (!dictionary)
            {
                continue;
            }

            auto [it, isNew] = spacesOfDictionary.try_emplace(DictionaryKey(dictionary, spaces));
            for (size_t item = 0; isNew && item < dictionary->getCount() && !isCanceled(); ++item)
            {
                const PDFObject& value = dictionary->getValue(item);
                int space = -1;
                if (dictionary == spaces)
                {
                    space = readSpace(value, spaces, 0);
                }
                else if (qstrcmp(category, "XObject") == 0)
                {
                    const PDFObject& object = m_document->getObject(value);
                    if (object.isStream() && isName(object.getStream()->getDictionary()->get("Subtype"), "Image"))
                    {
                        space = readImage(object.getStream(), spaces);
                    }
                }
                else if (qstrcmp(category, "Shading") == 0)
                {
                    space = readShading(value, spaces);
                }
                else if (const PDFDictionary* pattern = m_document->getDictionaryFromObject(value))
                {
                    space = readShading(pattern->get("Shading"), spaces);
                }

                if (space >= 0 && m_list.spaces[size_t(space)].uses == Space::UseNone)
                {
                    it->second.insert(space);
                }
            }

            if (!takeResourceEntries(it->second.size()))
            {
                break;
            }
            for (const int space : it->second)
            {
                uses[i][space] = Space::UseResourceOnly;
                isFound = true;
            }
        }
    }

    if (isFound)
    {
        std::vector<const std::vector<size_t>*> children;
        for (const PDFResourceWalkNode& node : m_walk.nodes)
        {
            children.push_back(&node.children);
        }
        collectPages(uses, children);
    }
}

void PDFDocumentColorSpaceReader::addOutputIntent(const PDFOutputIntent& intent, PDFInteger pageIndex)
{
    // 14.11.5, Table 401: /S, /OutputConditionIdentifier, /OutputCondition, /Info, /DestOutputProfile
    const QByteArray subtype = intent.getSubtype();
    QString text = subtype == "GTS_PDFX" ? QStringLiteral("PDF/X") : (subtype == "GTS_PDFA1" ? QStringLiteral("PDF/A") : (subtype == "ISO_PDFE1" ? QStringLiteral("PDF/E") : getName(subtype)));
    for (const QString* condition : { &intent.getOutputConditionIdentifier(), &intent.getOutputCondition(), &intent.getInfo() })
    {
        if (!condition->trimmed().isEmpty())
        {
            text += (text.isEmpty() ? QString() : QStringLiteral(": ")) + condition->trimmed().left(512);
            break;
        }
    }

    int index = -1;
    const PDFObject& profile = intent.getOutputProfile();
    if (m_document->getObject(profile).isStream())
    {
        PDFArrayBuilder builder;
        builder.appendItem(PDFObject::createName(QByteArray(COLOR_SPACE_NAME_ICCBASED)));
        builder.appendItem(profile);
        index = createSpace(PDFObject::createArray(std::move(builder)), nullptr);
        if (index >= 0 && m_list.spaces[size_t(index)].kind == Kind::Unknown)
        {
            index = -1;
        }
    }
    if (index < 0)
    {
        // Only the name of a printing condition, or a profile, which cannot be read
        Space space;
        space.kind = Kind::OutputCondition;
        index = add(std::move(space), QByteArray::number(int(Kind::OutputCondition)) + ' ' + text.toUtf8(), nullptr);
    }
    if (index < 0)
    {
        return;
    }

    Space& space = m_list.spaces[size_t(index)];
    space.uses |= Space::UseOutputIntent;
    if (!text.isEmpty() && !space.outputIntents.contains(text) && space.outputIntents.size() < int(PDFCMSManager::MAXIMUM_OUTPUT_INTENTS))
    {
        space.outputIntents << text;
    }
    if (pageIndex >= 0 && std::find(space.pageIndices.cbegin(), space.pageIndices.cend(), pageIndex) == space.pageIndices.cend())
    {
        space.pageIndices.push_back(pageIndex);
    }
}

void PDFDocumentColorSpaceReader::readOutputIntents()
{
    size_t count = 0;
    for (const PDFOutputIntent& intent : m_document->getCatalog()->getOutputIntents())
    {
        if (++count > PDFCMSManager::MAXIMUM_OUTPUT_INTENTS)
        {
            m_list.isLimitReached = true;
            break;
        }
        addOutputIntent(intent, -1);
    }

    // PDF 2.0: the output intents of a page (Table 31)
    for (const auto& [pageIndex, node] : m_walk.pages)
    {
        const PDFDictionary* page = m_document->getDictionaryFromObject(m_walk.nodes[node].object);
        const PDFObject& intents = page ? m_document->getObject(page->get("OutputIntents")) : PDFObject();
        for (size_t i = 0; intents.isArray() && i < intents.getArray()->getCount() && !isCanceled(); ++i)
        {
            if (i >= PDFCMSManager::MAXIMUM_OUTPUT_INTENTS)
            {
                m_list.isLimitReached = true;
                break;
            }
            addOutputIntent(PDFOutputIntent::parse(&m_document->getStorage(), intents.getArray()->getItem(i)), pageIndex);
        }
    }
}

PDFDocumentColorSpaceList PDFDocumentColorSpaceReader::read(const std::vector<PDFInteger>& pageIndices)
{
    m_profileCache.setDocument(m_document);
    m_walk = PDFResourceWalk::walk(m_document, pageIndices, PDFResourceWalk::Options(), m_control);
    m_list.isLimitReached = m_walk.isLimitReached;

    // The contents in parallel, each owner into its own scan
    m_scans.resize(m_walk.nodes.size());
    PDFIntegerRange<size_t> range(0, m_walk.nodes.size());
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, range.begin(), range.end(), [this](size_t index) { m_scans[index] = scanNode(m_walk.nodes[index]); });

    // The owners, their resources and the uses of their contents. The walk is breadth first: a caller is before
    // the form, which has no resources of its own and takes the ones of its caller
    m_nodes.resize(m_walk.nodes.size());
    m_calls.resize(m_walk.nodes.size());
    for (size_t i = 0; i < m_walk.nodes.size(); ++i)
    {
        m_nodes[i].resources = m_document->getDictionaryFromObject(m_walk.nodes[i].resources);
        if (const PDFDictionary* object = m_document->getDictionaryFromObject(m_walk.nodes[i].object))
        {
            m_nodeOfObject.emplace(object, i);
        }
    }
    for (size_t i = 0; i < m_walk.nodes.size(); ++i)
    {
        for (const size_t child : m_walk.nodes[i].children)
        {
            if (child < m_nodes.size() && !m_nodes[child].resources)
            {
                m_nodes[child].resources = m_nodes[i].resources;
            }
        }
    }
    for (size_t i = 0; i < m_nodes.size() && !isCanceled(); ++i)
    {
        resolveNode(i);
    }
    resolveInheritedColors();

    std::vector<std::map<int, quint32>> uses;
    std::vector<const std::vector<size_t>*> children;
    for (Node& node : m_nodes)
    {
        uses.push_back(std::move(node.uses));
        children.push_back(&node.children);
    }
    collectPages(uses, children);
    readOutputIntents();
    addResourceOnlySpaces();

    if (isCanceled() || m_walk.isCanceled)
    {
        PDFDocumentColorSpaceList list;
        list.isCanceled = true;
        return list;
    }

    // A space interned, but used by no reachable owner (a form, which nothing draws) and by no resources
    PDFDocumentColorSpaceList list;
    list.isLimitReached = m_list.isLimitReached;
    for (PDFDocumentColorSpace& space : m_list.spaces)
    {
        if (space.uses != Space::UseNone)
        {
            std::sort(space.pageIndices.begin(), space.pageIndices.end());
            space.pageIndices.erase(std::unique(space.pageIndices.begin(), space.pageIndices.end()), space.pageIndices.end());
            list.spaces.push_back(std::move(space));
        }
    }
    std::stable_sort(list.spaces.begin(), list.spaces.end(), [](const PDFDocumentColorSpace& left, const PDFDocumentColorSpace& right) { return left.kind < right.kind; });
    return list;
}

PDFDocumentColorSpaceList PDFDocumentColorSpaceList::read(const PDFDocument* document, const PDFOperationControl* control)
{
    if (!document)
    {
        return PDFDocumentColorSpaceList();
    }

    std::vector<PDFInteger> pageIndices(document->getCatalog()->getPageCount(), 0);
    std::iota(pageIndices.begin(), pageIndices.end(), PDFInteger(0));
    PDFDocumentColorSpaceReader reader(document, control);
    return reader.read(pageIndices);
}

bool PDFDocumentColorSpaceList::hasColorSpace(const PDFDocument* document, const PDFOperationControl* control)
{
    if (!document)
    {
        return false;
    }
    if (!document->getCatalog()->getOutputIntents().empty())
    {
        return true;
    }

    // The first page decides nearly always; the parts grow, so a document of blank pages is read once
    const PDFInteger pageCount = PDFInteger(document->getCatalog()->getPageCount());
    PDFInteger partSize = 1;
    for (PDFInteger first = 0; first < pageCount && !PDFOperationControl::isOperationCanceled(control); first += partSize, partSize *= 4)
    {
        std::vector<PDFInteger> pageIndices(size_t(qMin(partSize, pageCount - first)), 0);
        std::iota(pageIndices.begin(), pageIndices.end(), first);
        PDFDocumentColorSpaceReader reader(document, control);
        if (!reader.read(pageIndices).spaces.empty())
        {
            return true;
        }
    }
    return false;
}

}   // namespace pdf
