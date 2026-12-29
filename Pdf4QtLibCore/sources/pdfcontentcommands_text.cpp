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

// Edit Content, stage E2, package P21 (the core of the text): the commands of the text
// over the engine of the commands. Every command reads the model of the
// text from the version of the container before the command (PDFContentTextModel::create),
// changes the model, writes it canonically (PDFContentTextWriter) and puts the written nodes in the
// place of the children of the text object (its identifier stays).

#include "pdfcontentcommands_text.h"
#include "pdfcontentcolor.h"
#include "pdfcontentcommandengine.h"
#include "pdfcontentstreamtext.h"
#include "pdfcontenttextlayout.h"
#include "pdfcontenttextwriter.h"
#include "pdfexception.h"
#include "pdfparser.h"

#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>

namespace pdf
{

/// Functions shared by the commands of the text (static; private to this file)
class PDFContentTextCommandHelper
{
public:
    PDFContentTextCommandHelper() = delete;

    using Work = PDFContentCommandWork;
    using Helper = PDFContentCommandHelper;
    using State = PDFContentCommandState;
    using Kind = PDFContentNodeKind;
    using Item = PDFContentTextModelItem;
    using Property = PDFContentStateProperty;

    /// The longest Unicode value of one glyph (SetGlyphUnicode), in UTF-16 code units
    static constexpr qsizetype MAXIMUM_UNICODE_LENGTH = PDFFont::MAXIMUM_ENCODING_TEXT_LENGTH;

    /// The code of a glyph of a fallback font as a number: all of its bytes, the high-order one first (one byte of a
    /// Type 3 font, two of an embedded font - pdfcontentfonts.h, contract 3)
    static unsigned int getCodeNumber(const QByteArray& code)
    {
        unsigned int number = 0;
        for (const char byte : code)
        {
            number = (number << 8) | unsigned(quint8(byte));
        }
        return number;
    }

    /// The text with every line break as U+000A; false for a text, which is too long or has
    /// a refused character
    static bool normalizeText(const QString& text, QString* normalized, QString* errorText)
    {
        if (text.size() > PDFContentTextModel::MAXIMUM_TEXT_LENGTH)
        {
            *errorText = PDFContentTextCommands::tr("The text is longer than %Ln character(s).", nullptr, int(PDFContentTextModel::MAXIMUM_TEXT_LENGTH));
            return false;
        }

        QString result = text;
        result.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        result.replace(QChar(u'\r'), QChar(u'\n'));
        result.replace(QChar(0x2028), QChar(u'\n'));

        for (const uint value : result.toUcs4())
        {
            if (value != U'\n' && PDFContentTextModel::isRefusedCharacter(char32_t(value)))
            {
                *errorText = PDFContentTextCommands::tr("The text has a character, which cannot be written (a control or a direction character).");
                return false;
            }
        }

        // A lone surrogate is a refused character too (toUcs4 gives it as U+FFFD)
        for (qsizetype i = 0; i < result.size(); ++i)
        {
            const QChar character = result[i];
            if (character.isHighSurrogate() && (i + 1 >= result.size() || !result[i + 1].isLowSurrogate()))
            {
                *errorText = PDFContentTextCommands::tr("The text has a character, which cannot be written (a control or a direction character).");
                return false;
            }
            if (character.isLowSurrogate() && (i == 0 || !result[i - 1].isHighSurrogate()))
            {
                *errorText = PDFContentTextCommands::tr("The text has a character, which cannot be written (a control or a direction character).");
                return false;
            }
        }

        *normalized = result;
        return true;
    }

    /// The text object of a reference and its model, for a change
    static bool getText(Work& work, const PDFContentNodeReference& reference, Work::Container** container, PDFContentNodePointer* node, PDFContentTextModel* model, bool isEditableRequired, QString* errorText)
    {
        *node = work.getNode(reference, container, errorText);
        if (!*node)
        {
            return false;
        }

        if ((*node)->getKind() != Kind::TextObject)
        {
            *errorText = PDFContentTextModel::getEditabilityText(PDFContentTextEditability::NotText);
            return false;
        }

        *model = PDFContentTextModel::create(*(*container)->source, reference.node);
        if (isEditableRequired && !model->isEditable())
        {
            *errorText = PDFContentTextModel::getEditabilityText(model->getEditability());
            return false;
        }
        return true;
    }

    static PDFContentOperationSpan shift(PDFContentOperationSpan span, size_t base)
    {
        span.first += base;
        return span;
    }

    /// The written nodes under a text object (ids from the session)
    static bool insertResultNodes(Work& work, Work::Container* container, PDFContentNodeId textId, const PDFContentTextWriteResult& result, size_t base, QString* errorText)
    {
        std::vector<PDFContentNodeId> ids(result.nodes.size());
        std::vector<PDFContentNodeId> markedContents;
        for (size_t i = 0; i < result.nodes.size(); ++i)
        {
            const PDFContentTextWriteResult::Node& node = result.nodes[i];
            PDFContentNode::Data data = node.data;
            data.id = work.getSession()->allocateNodeId();
            data.prefix = shift(data.prefix, base);
            data.suffix = shift(data.suffix, base);
            ids[i] = data.id;

            const PDFContentNodeId parentId = (node.parent >= 0 && size_t(node.parent) < i) ? ids[size_t(node.parent)] : textId;
            const bool isMarkedContent = data.kind == Kind::MarkedContent;
            if (data.kind == Kind::TextShow)
            {
                // R9-7: the clip flag of a show as the tree builder gives it (ISO 32000-2, 9.3.6)
                const PDFFont* font = data.textState.font.data();
                data.hasClipEffect = int(data.textState.renderingMode) >= int(TextRenderingMode::FillClip) && !(font && font->getFontType() == FontType::Type3);
            }
            if (!work.insertNode(container, std::move(data), parentId, -1, errorText))
            {
                return false;
            }
            if (isMarkedContent)
            {
                markedContents.push_back(ids[i]);
            }
        }

        // The leak of a marked content is the leak of its children (the innermost first)
        for (auto it = markedContents.rbegin(); it != markedContents.rend(); ++it)
        {
            work.refreshLeaks(container, *it);
        }
        return true;
    }

    static size_t appendOperations(Work& work, Work::Container* container, const PDFContentTextWriteResult& result)
    {
        const size_t base = container->editor->getOperations().getCount();
        for (const PDFContentOperation& operation : result.operations)
        {
            work.appendOperation(container, operation);
        }
        return base;
    }

    /// The written model in the place of the children of the text object (its identifier stays)
    /// \param override The own override the node gets (R9-1, R9-2: a part of it was baked into the model); no value:
    ///        the node keeps its override
    /// \param isClipping The written text adds to the clipping path (R9-7: the flags and the leak of the node follow it)
    static bool replaceChildren(Work& work,
                                Work::Container* container,
                                PDFContentNodeId textId,
                                const PDFContentTextWriteResult& result,
                                const std::optional<PDFContentStateLeak>& leak,
                                const std::optional<std::optional<PDFContentStateOverride>>& override,
                                bool isClipping,
                                QString* errorText)
    {
        const PDFContentNodePointer node = container->editor->getNode(textId);
        if (!node)
        {
            *errorText = PDFTranslationContext::tr("The object does not exist.");
            return false;
        }

        // The children are taken away without a residual state run: the text object as a whole
        // keeps its leak (the rewrite ends in the state the original left behind, R-3)
        std::vector<PDFContentNodeId> children;
        for (const PDFContentNodePointer& child : node->getChildren())
        {
            children.push_back(child->getId());
        }
        for (const PDFContentNodeId childId : children)
        {
            work.eraseNode(container, childId);
        }

        const size_t base = appendOperations(work, container, result);

        PDFContentNode::Data data = node->getData();
        data.prefix = shift(result.prefix, base);
        data.suffix = shift(result.suffix, base);
        data.isModified = true;
        data.boundingBox = result.boundingBox;
        if (leak)
        {
            data.leak = *leak;
        }
        if (override)
        {
            data.override = *override;
        }
        data.hasClipEffect = isClipping;
        data.clipsByText = isClipping;
        data.leak.isClipChanged = isClipping;
        const PDFContentNodeId parentId = data.parentId;
        work.setNodeData(container, textId, std::move(data));

        if (!insertResultNodes(work, container, textId, result, base, errorText))
        {
            return false;
        }

        // R12-3: the marked contents around the text take its clip flag (and its leak) - Group / Ungroup and the canvas
        // read them
        work.refreshLeaks(container, parentId);
        return true;
    }

    /// A new text object with the written model at a place
    static bool insertTextObject(Work& work,
                                 Work::Container* container,
                                 PDFContentNodeId parentId,
                                 PDFInteger index,
                                 const State& state,
                                 const PDFContentStateLeak& leak,
                                 bool hasClipEffect,
                                 const PDFContentTextWriteResult& result,
                                 PDFContentNodeId* textId,
                                 QString* errorText)
    {
        const size_t base = appendOperations(work, container, result);

        PDFContentNode::Data data;
        data.kind = Kind::TextObject;
        data.id = work.getSession()->allocateNodeId();
        data.state = state.resolved;
        data.symbolicState = state.symbolic;
        data.prefix = shift(result.prefix, base);
        data.suffix = shift(result.suffix, base);
        data.boundingBox = result.boundingBox;
        data.leak = leak;
        data.isModified = true;
        data.hasClipEffect = hasClipEffect;
        data.clipsByText = hasClipEffect;
        *textId = data.id;

        if (!work.insertNode(container, std::move(data), parentId, index, errorText))
        {
            return false;
        }
        if (!insertResultNodes(work, container, *textId, result, base, errorText))
        {
            return false;
        }

        // R12-3: the marked contents around the new text take its clip flag and its leak
        work.refreshLeaks(container, parentId);
        return true;
    }

    /// A copy of a resolved state changed by a function. The soft mask flag is kept (the
    /// constructor of a resolved state reads it from the pointer of the processor state; the
    /// marker is never dereferenced).
    static PDFContentResolvedStatePointer createState(const PDFContentResolvedState& base, const std::function<void(PDFPageContentProcessorState&)>& change)
    {
        static const PDFObject softMaskMarker = PDFObject::createDictionary(PDFDictionaryBuilder());

        PDFPageContentProcessorState state = base.getState();
        change(state);
        state.setSoftMask(base.hasSoftMask() ? softMaskMarker.getDictionary() : nullptr);
        return std::make_shared<const PDFContentResolvedState>(state);
    }

    /// A run of another font with the rest of the state of \p base
    static PDFContentTextRun createFontRun(const PDFContentTextRun& base, const PDFFontPointer& font, PDFObjectReference fontReference)
    {
        PDFContentTextRun run = base;
        run.textState.font = font;
        run.textState.realizedFont.reset();
        run.fontObject = PDFObject::createReference(fontReference);
        run.isType3 = font && font->getFontType() == FontType::Type3;
        run.isFallback = true;
        run.isVertical = false;
        run.usesStandardMetrics = false;
        run.state = createState(*base.state, [&font](PDFPageContentProcessorState& state) { state.setTextFont(font); });

        PDFContentPropertySource source;
        source.origin = PDFContentPropertySource::Origin::Operator;
        source.object = run.fontObject;
        run.symbolicState = std::make_shared<const PDFContentSymbolicState>(base.symbolicState->withSource(Property::Font, source));
        return run;
    }

    /// The run of a fallback font: an existing one of the same font and base state, else a new one
    static size_t getFontRun(PDFContentTextModel* model, size_t baseRun, const PDFContentFallbackGlyph& glyph, std::map<std::pair<size_t, PDFObjectReference>, size_t>* cache)
    {
        const auto key = std::make_pair(baseRun, glyph.font);
        auto it = cache->find(key);
        if (it != cache->end())
        {
            return it->second;
        }

        size_t index = 0;
        *model = model->withRun(createFontRun(model->getRuns()[baseRun], glyph.fontPointer, glyph.font), &index);
        (*cache)[key] = index;
        return index;
    }

    /// getFontRun over a list of runs, which a model takes afterwards (the runs of several typed texts
    /// collected without a copy of the model per new run)
    static size_t getFontRun(std::vector<PDFContentTextRun>* runs, size_t baseRun, const PDFContentFallbackGlyph& glyph, std::map<std::pair<size_t, PDFObjectReference>, size_t>* cache)
    {
        const auto key = std::make_pair(baseRun, glyph.font);
        auto it = cache->find(key);
        if (it != cache->end())
        {
            return it->second;
        }

        const size_t index = runs->size();
        runs->push_back(createFontRun((*runs)[baseRun], glyph.fontPointer, glyph.font));
        (*cache)[key] = index;
        return index;
    }

    /// The runs of fallback fonts use the newest version of their font (it has every code of the
    /// older ones), so a text names one version of a font
    static void refreshFallbackRuns(PDFContentEditSession* session, PDFContentTextModel* model)
    {
        PDFContentFontProvider* provider = session->getFontProvider();
        std::vector<PDFContentTextRun> runs = model->getRuns();
        bool isChanged = false;
        for (PDFContentTextRun& run : runs)
        {
            if (!run.isFallback || !run.fontObject.isReference())
            {
                continue;
            }

            const PDFObjectReference reference = run.fontObject.getReference();
            const PDFObjectReference latest = provider->getLatestFont(session, reference);
            const PDFFontPointer font = provider->getFont(latest);
            if (latest.isValid() && latest != reference && font)
            {
                PDFContentTextRun base = run;
                run = createFontRun(base, font, latest);
                isChanged = true;
            }
        }

        if (!isChanged)
        {
            return;
        }

        // Runs of one version with the same state are one run again (one show per line and run, so the typed text is
        // written the same, whichever version its characters came from first): only runs of the same font are compared
        std::vector<size_t> target(runs.size());
        std::map<PDFObjectReference, std::vector<size_t>> runsOfFont;
        for (size_t i = 0; i < runs.size(); ++i)
        {
            target[i] = i;
            if (!runs[i].isFallback || !runs[i].fontObject.isReference())
            {
                continue;
            }

            std::vector<size_t>& candidates = runsOfFont[runs[i].fontObject.getReference()];
            for (const size_t candidate : candidates)
            {
                if (isSameRun(runs[candidate], runs[i]))
                {
                    target[i] = candidate;
                    break;
                }
            }
            if (target[i] == i)
            {
                candidates.push_back(i);
            }
        }

        std::vector<size_t> itemRuns;
        itemRuns.reserve(model->getItemCount());
        for (const PDFContentTextModelItem& item : model->getItems())
        {
            itemRuns.push_back(item.run < target.size() ? target[item.run] : item.run);
        }
        *model = model->withRuns(std::move(runs), itemRuns);
    }

    /// Two runs write their glyphs the same: the same font object and text state, the same graphics state
    static bool isSameRun(const PDFContentTextRun& left, const PDFContentTextRun& right)
    {
        const PDFContentTextState& a = left.textState;
        const PDFContentTextState& b = right.textState;
        if (!(left.fontObject == right.fontObject) || a.font != b.font || a.fontSize != b.fontSize || a.characterSpacing != b.characterSpacing ||
            a.wordSpacing != b.wordSpacing || a.horizontalScaling != b.horizontalScaling || a.rise != b.rise || a.leading != b.leading ||
            a.renderingMode != b.renderingMode || !left.state || !right.state)
        {
            return false;
        }
        return left.state->getCurrentTransformationMatrix() == right.state->getCurrentTransformationMatrix() &&
               left.state->hasSoftMask() == right.state->hasSoftMask() && PDFContentResolvedState::getDifference(*left.state, *right.state).isEmpty();
    }

    /// The outline of a code in the realized font of a run (nullptr, when it has none)
    static const PDFGlyphOutline* getOutline(const PDFContentTextRun& run, const QByteArray& bytes, unsigned int code)
    {
        if (!run.textState.realizedFont)
        {
            return nullptr;
        }

        TextSequence sequence;
        PDFRenderErrorReporterDummy reporter;
        try
        {
            run.textState.realizedFont->fillTextSequence(bytes, sequence, &reporter);
        }
        catch (const PDFException&)
        {
            return nullptr;
        }
        catch (const PDFRendererException&)
        {
            return nullptr;
        }

        for (const TextSequenceItem& item : sequence.items)
        {
            if (item.code == code)
            {
                return item.glyph;
            }
        }
        return nullptr;
    }

    /// A text typed into a range of a model: the items [first, first + count) are replaced by it
    struct TypedText
    {
        size_t first = 0;
        size_t count = 0;
        QString text;
        bool isLineStart = false;   ///< For count 0: see typeText
    };

    /// Types a text into the model at a position (the three steps)
    /// \param end The position behind the typed text
    static bool typeText(PDFContentEditSession* session, PDFContentTextModel* model, size_t position, const QString& text, size_t* end, QString* errorText)
    {
        return typeText(session, model, position, text, false, end, errorText);
    }

    /// \param isLineStart A position on a line boundary is the start of the next line (the caret there), not the end
    ///        of the line before it
    static bool typeText(PDFContentEditSession* session, PDFContentTextModel* model, size_t position, const QString& text, bool isLineStart, size_t* end, QString* errorText)
    {
        *end = position;
        if (text.isEmpty())
        {
            return true;
        }

        std::vector<size_t> ends;
        if (!typeTexts(session, model, { TypedText{ position, 0, text, isLineStart } }, &ends, errorText))
        {
            return false;
        }
        *end = ends.front();
        return true;
    }

    /// Texts typed into ranges of a model in one pass: the items of every text are made first (the three
    /// steps of typing for each character, the runs of fallback fonts collected for all texts), then the
    /// model replaces all ranges at once (PDFContentTextModel::replacedRanges) - proportional to the model
    /// and to the texts, also for many ranges. A range belongs to the line of its first item, so a text
    /// replacing the start of a line stays at the start of that line.
    /// \param texts Ordered by the position; a range ends at or in front of the start of the next one
    /// \param ends For each text the position behind it in the changed model
    static bool typeTexts(PDFContentEditSession* session, PDFContentTextModel* model, const std::vector<TypedText>& texts, std::vector<size_t>* ends, QString* errorText)
    {
        std::vector<PDFContentTextRun> runs = model->getRuns();
        const size_t runCount = runs.size();
        std::map<std::pair<size_t, PDFObjectReference>, size_t> runCache;

        std::vector<PDFContentTextReplacement> replacements;
        replacements.reserve(texts.size());
        for (const TypedText& typed : texts)
        {
            PDFContentTextReplacement replacement;
            replacement.first = typed.first;
            replacement.count = typed.count;
            replacement.isLineStart = typed.isLineStart;
            replacement.lines.emplace_back();
            if (!typed.text.isEmpty() &&
                !encodeText(session, *model, typed.first, typed.count > 0 || typed.isLineStart, typed.text, &runs, &runCache, &replacement.lines, errorText))
            {
                return false;
            }
            replacements.push_back(std::move(replacement));
        }

        const PDFContentTextModel base = runs.size() != runCount ? model->withRunsOnly(std::move(runs)) : *model;
        std::optional<PDFContentTextModel> result = base.replacedRanges(std::move(replacements), ends);
        if (!result)
        {
            *errorText = PDFContentTextCommands::tr("The range is not inside of the text.");
            return false;
        }

        *model = std::move(*result);
        refreshFallbackRuns(session, model);
        return true;
    }

    /// The items of a text typed at a position, between its line breaks: each character in the font of the
    /// run at the position, else in a fallback font (a run of its own, appended to \p runs), else without
    /// a font (the page cannot be written until it is removed)
    /// \param isLineStart A position on a line boundary takes the run of the next line
    static bool encodeText(PDFContentEditSession* session,
                           const PDFContentTextModel& model,
                           size_t position,
                           bool isLineStart,
                           const QString& text,
                           std::vector<PDFContentTextRun>* runs,
                           std::map<std::pair<size_t, PDFObjectReference>, size_t>* runCache,
                           std::vector<std::vector<Item>>* lines,
                           QString* errorText)
    {
        const std::optional<size_t> baseRun = model.getRunAt(position, isLineStart);
        if (!baseRun || *baseRun >= runs->size())
        {
            *errorText = PDFContentTextCommands::tr("The text has no font, in which characters can be typed.");
            return false;
        }

        const QList<uint> codePoints = text.toUcs4();
        const PDFContentTextRun base = (*runs)[*baseRun];
        const PDFFont* font = base.textState.font.data();

        // Step 1 for every character; the others go to the fallback fonts in one call
        std::vector<QByteArray> codes(size_t(codePoints.size()));
        std::u32string fallback;
        for (qsizetype i = 0; i < codePoints.size(); ++i)
        {
            const char32_t codePoint = char32_t(codePoints[i]);
            if (codePoint == U'\n')
            {
                continue;
            }

            codes[size_t(i)] = model.encodeInRun(*baseRun, codePoint);
            if (codes[size_t(i)].isEmpty())
            {
                fallback.push_back(codePoint);
            }
        }

        std::vector<PDFContentFallbackGlyph> glyphs;
        if (!fallback.empty())
        {
            PDFContentFontRequest request;
            request.similarToFont = base.textState.font;
            if (base.isFallback && base.fontObject.isReference())
            {
                // A fallback font continues in the fonts of its own request; a fallback font the provider does not know
                // (pasted from another session) asks for a font similar to it
                const std::optional<PDFContentFontRequest> fallbackRequest = session->getFontProvider()->getRequest(base.fontObject.getReference());
                if (fallbackRequest)
                {
                    request = *fallbackRequest;
                }
            }
            glyphs = session->getFontProvider()->encode(session, fallback, request);
        }

        lines->assign(1, std::vector<Item>());
        size_t fallbackIndex = 0;

        for (qsizetype i = 0; i < codePoints.size(); ++i)
        {
            const char32_t codePoint = char32_t(codePoints[i]);
            if (codePoint == U'\n')
            {
                lines->emplace_back();
                continue;
            }

            Item item;
            item.kind = Item::Kind::Glyph;
            item.text = QString::fromUcs4(&codePoint, 1);

            const QByteArray& bytes = codes[size_t(i)];
            if (!bytes.isEmpty())
            {
                // Step 1: the font of the text
                const std::vector<PDFContentTextLayout::Code> decoded = PDFContentTextLayout::decodeString(font, bytes);
                item.run = *baseRun;
                item.codeBytes = bytes;
                item.code = decoded.empty() ? 0 : decoded.front().code;
                item.cid = decoded.empty() ? 0 : decoded.front().cid;
                item.width = PDFContentTextModel::getWidth(font, bytes, item.code, item.cid);
                item.isWordSpace = bytes.size() == 1 && bytes.front() == ' ';
                item.hasOutline = true;
                item.outline = getOutline(base, bytes, item.code);
            }
            else
            {
                const PDFContentFallbackGlyph& glyph = glyphs[fallbackIndex++];
                if (glyph.isEncoded)
                {
                    // Step 2: a fallback font (a run of its own)
                    item.run = getFontRun(runs, *baseRun, glyph, runCache);
                    item.codeBytes = glyph.code;
                    item.code = getCodeNumber(glyph.code);
                    item.cid = item.code;
                    item.width = glyph.width;
                    item.hasOutline = true;
                }
                else
                {
                    // Step 3: no font has it; the page cannot be written until it is removed
                    item.run = *baseRun;
                    item.isWithoutFont = true;
                    item.width = 0.5;
                }
            }

            lines->back().push_back(std::move(item));
        }
        return true;
    }

    /// The width of a wrap in the line space of the first line
    static PDFReal getLineWidth(const PDFContentTextModel& model, PDFReal width)
    {
        const QTransform lineMatrix = model.getLines().empty() ? model.getStartMatrix() : model.getLines().front().matrix;
        const QTransform matrix = lineMatrix * model.getMatrix();
        const QPointF axis = matrix.map(QPointF(1.0, 0.0)) - matrix.map(QPointF(0.0, 0.0));
        const PDFReal length = std::hypot(axis.x(), axis.y());
        return (length > 0.0 && std::isfinite(length)) ? width / length : width;
    }

    static int getAlignment(PDFContentTextAlignment alignment)
    {
        switch (alignment)
        {
            case PDFContentTextAlignment::Center:
                return 1;
            case PDFContentTextAlignment::Right:
                return 2;
            default:
                return 0;
        }
    }

    static bool checkWrap(const std::optional<PDFContentTextWrapOptions>& wrap, QString* errorText)
    {
        if (wrap && wrap->isEnabled && (!(wrap->width > 0.0) || !std::isfinite(wrap->width)))
        {
            *errorText = PDFContentTextCommands::tr("The width of a wrapped text must be a positive number.");
            return false;
        }
        return true;
    }

    /// A text string of PDF (ISO 32000-2, 7.9.2.2): UTF-16BE with the byte order mark
    static QByteArray toTextString(const QString& text)
    {
        QByteArray bytes("\xFE\xFF", 2);
        for (const QChar character : text)
        {
            bytes.append(char((character.unicode() >> 8) & 0xFF));
            bytes.append(char(character.unicode() & 0xFF));
        }
        return bytes;
    }

    /// A wrap with /ActualText, which said the text of its items before the
    /// edit, says the new text afterwards; any other one is kept (the GUI shows a notice)
    static PDFContentTextModel updateActualTexts(const PDFContentEditSession* session,
                                                 const PDFContentContainer& container,
                                                 const PDFContentTextModel& before,
                                                 const PDFContentTextModel& after,
                                                 size_t first,
                                                 size_t count)
    {
        return updateActualTexts(session, container, before, after, { std::make_pair(first, count) });
    }

    /// The wrap [wrapFirst, wrapEnd] of the model before an edit is touched by one of the ranges (ordered
    /// by their first item, not overlapping, an insertion in front of a range at the same position): a
    /// range overlaps it, an insertion is inside of it or at its ends
    static bool isWrapTouched(const std::vector<std::pair<size_t, size_t>>& ranges, size_t wrapFirst, size_t wrapEnd)
    {
        auto it = std::lower_bound(ranges.cbegin(), ranges.cend(), wrapFirst, [](const std::pair<size_t, size_t>& range, size_t value) { return range.first < value; });
        if (it != ranges.cend() && (it->second == 0 ? it->first <= wrapEnd : it->first < wrapEnd))
        {
            return true;
        }
        if (it != ranges.cbegin())
        {
            const std::pair<size_t, size_t>& previous = *std::prev(it);
            return previous.second > 0 && previous.first + previous.second > wrapFirst;
        }
        return false;
    }

    /// updateActualTexts after many ranges were edited at once (\p ranges as isWrapTouched takes them)
    static PDFContentTextModel updateActualTexts(const PDFContentEditSession* session,
                                                 const PDFContentContainer& container,
                                                 const PDFContentTextModel& before,
                                                 const PDFContentTextModel& after,
                                                 const std::vector<std::pair<size_t, size_t>>& ranges)
    {
        std::vector<PDFContentTextWrap> wraps = after.getWraps();
        if (wraps.size() != before.getWraps().size())
        {
            return after;
        }

        bool isChanged = false;
        for (size_t i = 0; i < wraps.size(); ++i)
        {
            const PDFContentTextWrap& old = before.getWraps()[i];
            if (!old.actualText)
            {
                continue;
            }

            const size_t wrapEnd = old.firstItem + old.itemCount;
            if (!isWrapTouched(ranges, old.firstItem, wrapEnd) || *old.actualText != before.getText(old.firstItem, old.itemCount))
            {
                continue;
            }

            const PDFContentNodePointer node = container.getNode(old.node);
            PDFObject properties = node ? node->getData().properties : PDFObject();
            if (properties.isReference() && session && session->getDocument())
            {
                properties = session->getDocument()->getObjectByReference(properties.getReference());
            }
            if (!properties.isDictionary())
            {
                continue;
            }

            const QString newText = after.getText(wraps[i].firstItem, wraps[i].itemCount);
            PDFDictionaryBuilder builder(*properties.getDictionary());
            builder.setEntry(PDFInplaceOrMemoryString("ActualText"), PDFObject::createString(toTextString(newText)));
            wraps[i].newProperties = PDFObject::createDictionary(std::move(builder));
            wraps[i].actualText = newText;
            isChanged = true;
        }

        return isChanged ? after.withWraps(std::move(wraps)) : after;
    }

    /// Writes a model and puts it in place of the text
    /// \param override See replaceChildren
    static bool rewrite(Work& work,
                        Work::Container* container,
                        PDFContentNodeId textId,
                        const PDFContentTextModel& model,
                        const std::optional<PDFContentStateLeak>& leak,
                        QString* errorText,
                        const std::optional<std::optional<PDFContentStateOverride>>& override = std::nullopt)
    {
        const PDFContentTextWriteResult result = PDFContentTextWriter::write(*container->source, model);
        if (!result.isSuccess)
        {
            *errorText = result.errorText;
            return false;
        }
        return replaceChildren(work, container, textId, result, leak, override, isClipping(model), errorText);
    }

    /// A device color as the processor resolves it (for the display of the canvas): by the color management of the
    /// session with the rendering intent of the state
    static bool setDeviceColor(const PDFContentEditSession* session, PDFPageContentProcessorState& state, const PDFContentColorValue& color, bool isStroking)
    {
        PDFContentColorFamily family = PDFContentColorFamily::Unknown;
        QSharedPointer<PDFAbstractColorSpace> space;
        if (color.deviceSpace == "DeviceGray" && color.components.size() == 1)
        {
            family = PDFContentColorFamily::DeviceGray;
            space.reset(new PDFDeviceGrayColorSpace());
        }
        else if (color.deviceSpace == "DeviceRGB" && color.components.size() == 3)
        {
            family = PDFContentColorFamily::DeviceRGB;
            space.reset(new PDFDeviceRGBColorSpace());
        }
        else if (color.deviceSpace == "DeviceCMYK" && color.components.size() == 4)
        {
            family = PDFContentColorFamily::DeviceCMYK;
            space.reset(new PDFDeviceCMYKColorSpace());
        }
        else
        {
            return false;
        }

        PDFColor original;
        for (const PDFReal component : color.components)
        {
            original.push_back(PDFColorComponent(component));
        }

        const QColor resolved = PDFContentColorSpaces::getDisplayColor(session, PDFContentColor{ PDFContentColorSpace::createDevice(family), color.components }, state.getRenderingIntent());
        if (isStroking)
        {
            state.setStrokeColorSpace(space);
            state.setStrokeColor(resolved, original);
        }
        else
        {
            state.setFillColorSpace(space);
            state.setFillColor(resolved, original);
        }
        return true;
    }

    static bool isDeviceColor(const PDFContentColorValue& color)
    {
        const size_t count = color.deviceSpace == "DeviceGray" ? 1 : color.deviceSpace == "DeviceRGB" ? 3 : color.deviceSpace == "DeviceCMYK" ? 4 : 0;
        if (count == 0 || color.components.size() != count || color.isPattern())
        {
            return false;
        }
        return std::all_of(color.components.cbegin(), color.components.cend(), [](PDFReal value) { return std::isfinite(value) && value >= 0.0 && value <= 1.0; });
    }

    /// A run with changed properties of a SetTextProperties
    static PDFContentTextRun changeRun(const PDFContentEditSession* session, const PDFContentTextRun& base, const PDFContentTextProperties& properties)
    {
        PDFContentTextRun run = base;
        PDFContentTextState& textState = run.textState;
        if (properties.fontSize)
        {
            textState.fontSize = *properties.fontSize;
        }
        if (properties.characterSpacing)
        {
            textState.characterSpacing = *properties.characterSpacing;
        }
        if (properties.wordSpacing)
        {
            textState.wordSpacing = *properties.wordSpacing;
        }
        if (properties.horizontalScaling)
        {
            textState.horizontalScaling = *properties.horizontalScaling;
        }
        if (properties.rise)
        {
            textState.rise = *properties.rise;
        }
        if (properties.leading)
        {
            textState.leading = *properties.leading;
        }
        if (properties.renderingMode)
        {
            textState.renderingMode = *properties.renderingMode;
        }

        run.state = createState(*base.state, [session, &properties](PDFPageContentProcessorState& state)
        {
            if (properties.fontSize)
            {
                state.setTextFontSize(*properties.fontSize);
            }
            if (properties.characterSpacing)
            {
                state.setTextCharacterSpacing(*properties.characterSpacing);
            }
            if (properties.wordSpacing)
            {
                state.setTextWordSpacing(*properties.wordSpacing);
            }
            if (properties.horizontalScaling)
            {
                state.setTextHorizontalScaling(*properties.horizontalScaling);
            }
            if (properties.rise)
            {
                state.setTextRise(*properties.rise);
            }
            if (properties.leading)
            {
                state.setTextLeading(*properties.leading);
            }
            if (properties.renderingMode)
            {
                state.setTextRenderingMode(*properties.renderingMode);
            }
            if (properties.fillColor)
            {
                setDeviceColor(session, state, *properties.fillColor, false);
            }
            if (properties.strokeColor)
            {
                setDeviceColor(session, state, *properties.strokeColor, true);
            }
        });

        PDFContentSymbolicState symbolic = *base.symbolicState;
        for (const auto& color : { std::make_pair(Property::FillColor, properties.fillColor), std::make_pair(Property::StrokeColor, properties.strokeColor) })
        {
            if (color.second)
            {
                PDFContentPropertySource source;
                source.origin = PDFContentPropertySource::Origin::Operator;
                source.object = PDFObject::createName(color.second->deviceSpace);
                symbolic = symbolic.withSource(color.first, source);
            }
        }
        run.symbolicState = std::make_shared<const PDFContentSymbolicState>(std::move(symbolic));
        return run;
    }

    // ---- the own override of a text object baked into its model (R9-1, R9-2, R9-7, R9-8) ----

    /// A value of an override put into a state of the processor and its symbolic state, as the operator of the
    /// content would set it (the writer of the text reads it back by PDFContentCommandHelper::makeValue). False for
    /// a value, which a run cannot hold so: a soft mask (it is set by gs with the matrix of the wrap, which a text
    /// object cannot hold), a color of a named color space or a pattern, a value written by reference, a font.
    static bool bakeValue(const PDFContentEditSession* session, PDFPageContentProcessorState& state, PDFContentSymbolicState* symbolic, Property property, const PDFContentStateValue& value)
    {
        using ValueKind = PDFContentStateValue::Kind;
        const bool isReal = value.kind == ValueKind::Real && std::isfinite(value.real);
        const bool isInteger = value.kind == ValueKind::Integer;
        const bool isBoolean = value.kind == ValueKind::Boolean;

        PDFContentPropertySource source;
        source.origin = PDFContentPropertySource::Origin::Operator;

        switch (property)
        {
            case Property::LineWidth:
                if (!isReal)
                {
                    return false;
                }
                state.setLineWidth(value.real);
                break;

            case Property::LineCap:
                if (!isInteger)
                {
                    return false;
                }
                state.setLineCapStyle(PDFPageContentProcessor::convertLineCapToPenCapStyle(value.integer));
                break;

            case Property::LineJoin:
                if (!isInteger)
                {
                    return false;
                }
                state.setLineJoinStyle(PDFPageContentProcessor::convertLineJoinToPenJoinStyle(value.integer));
                break;

            case Property::MiterLimit:
                if (!isReal)
                {
                    return false;
                }
                state.setMitterLimit(value.real);
                break;

            case Property::DashPattern:
                if (value.kind != ValueKind::Dash)
                {
                    return false;
                }
                state.setLineDashPattern(value.dash);
                break;

            case Property::Flatness:
                if (!isReal)
                {
                    return false;
                }
                state.setFlatness(value.real);
                break;

            case Property::Smoothness:
                if (!isReal)
                {
                    return false;
                }
                state.setSmoothness(value.real);
                break;

            case Property::RenderingIntent:
            {
                // ISO 32000-2, 8.6.5.8
                if (value.kind != ValueKind::Name)
                {
                    return false;
                }
                RenderingIntent intent = RenderingIntent::RelativeColorimetric;
                if (value.name == "Perceptual")
                {
                    intent = RenderingIntent::Perceptual;
                }
                else if (value.name == "AbsoluteColorimetric")
                {
                    intent = RenderingIntent::AbsoluteColorimetric;
                }
                else if (value.name == "Saturation")
                {
                    intent = RenderingIntent::Saturation;
                }
                else if (value.name != "RelativeColorimetric")
                {
                    return false;
                }
                state.setRenderingIntentName(value.name);
                state.setRenderingIntent(intent);
                break;
            }

            case Property::TextRenderingMode:
                if (!isInteger || value.integer < 0 || value.integer > 7)
                {
                    return false;
                }
                state.setTextRenderingMode(TextRenderingMode(value.integer));
                break;

            case Property::TextKnockout:
                if (!isBoolean)
                {
                    return false;
                }
                state.setTextKnockout(value.boolean);
                break;

            case Property::AlphaStroking:
            case Property::AlphaFilling:
                if (!isReal || value.real < 0.0 || value.real > 1.0)
                {
                    return false;
                }
                if (property == Property::AlphaStroking)
                {
                    state.setAlphaStroking(value.real);
                }
                else
                {
                    state.setAlphaFilling(value.real);
                }
                break;

            case Property::BlendMode:
            {
                const BlendMode blendMode = value.kind == ValueKind::Name ? PDFBlendModeInfo::getBlendMode(value.name) : BlendMode::Invalid;
                if (blendMode == BlendMode::Invalid)
                {
                    return false;
                }
                state.setBlendMode(blendMode);
                break;
            }

            case Property::AlphaIsShape:
                if (!isBoolean)
                {
                    return false;
                }
                state.setAlphaIsShape(value.boolean);
                break;

            case Property::StrokeAdjustment:
                if (!isBoolean)
                {
                    return false;
                }
                state.setStrokeAdjustment(value.boolean);
                break;

            case Property::OverprintStroking:
            case Property::OverprintFilling:
            case Property::OverprintMode:
            {
                PDFOverprintMode mode = state.getOverprintMode();
                if (property == Property::OverprintMode)
                {
                    if (!isInteger)
                    {
                        return false;
                    }
                    mode.overprintMode = int(value.integer);
                }
                else if (!isBoolean)
                {
                    return false;
                }
                else if (property == Property::OverprintStroking)
                {
                    mode.overprintStroking = value.boolean;
                }
                else
                {
                    mode.overprintFilling = value.boolean;
                }
                state.setOverprintMode(mode);
                break;
            }

            case Property::FillColor:
            case Property::StrokeColor:
                if (value.kind != ValueKind::Color || !value.color.colorSpaceObject.isNull() || !isDeviceColor(value.color) ||
                    !setDeviceColor(session, state, value.color, property == Property::StrokeColor))
                {
                    return false;
                }
                source.object = PDFObject::createName(value.color.deviceSpace);
                break;

            default:
                return false;
        }

        *symbolic = symbolic->withSource(property, source);
        return true;
    }

    /// The runs of a model with the values of an override put into each of them (bakeValue)
    static bool bakeRuns(const PDFContentEditSession* session, PDFContentTextModel* model, const std::map<Property, PDFContentStateValue>& properties, QString* errorText)
    {
        if (properties.empty())
        {
            return true;
        }

        std::vector<PDFContentTextRun> runs = model->getRuns();
        for (PDFContentTextRun& run : runs)
        {
            if (!run.state || !run.symbolicState)
            {
                *errorText = PDFTranslationContext::tr("The graphics state of the object is not known.");
                return false;
            }

            bool isBaked = true;
            PDFContentSymbolicState symbolic = *run.symbolicState;
            run.state = createState(*run.state, [session, &properties, &symbolic, &isBaked](PDFPageContentProcessorState& state)
            {
                for (const auto& item : properties)
                {
                    isBaked = isBaked && bakeValue(session, state, &symbolic, item.first, item.second);
                }
            });
            if (!isBaked)
            {
                *errorText = PDFContentTextCommands::tr("The text was changed as a whole in a way, which cannot be given to its parts yet (a soft mask, a color space or a pattern of the whole text).");
                return false;
            }
            run.symbolicState = std::make_shared<const PDFContentSymbolicState>(std::move(symbolic));
            run.textState.renderingMode = run.state->getState().getTextRenderingMode();
        }

        *model = model->withRunsOnly(std::move(runs));
        return true;
    }

    /// Bakes the own override of a text object (R-1: the wrap q, cm, the properties, Q) into its model: the runs
    /// get the properties \p keys of the override (every property, when \p keys is nullptr), the glyphs its
    /// transform (only when every property is baked), so the text is written without that part of the override.
    /// \param remaining The override the node keeps (no value: none)
    static bool bakeOverride(const PDFContentEditSession* session, const PDFContentStateOverride* override, PDFContentTextModel* model, const PDFContentStatePropertySet* keys, std::optional<PDFContentStateOverride>* remaining, QString* errorText)
    {
        *remaining = override ? std::optional<PDFContentStateOverride>(*override) : std::nullopt;
        if (!override || override->isEmpty())
        {
            if (!keys)
            {
                remaining->reset();
            }
            return true;
        }

        std::map<Property, PDFContentStateValue> baked;
        for (const auto& item : override->properties)
        {
            if (!keys || keys->contains(item.first))
            {
                baked.insert(item);
            }
        }

        QTransform inverse;
        if (!keys && !Helper::invertMatrix(override->transform, &inverse))
        {
            *errorText = PDFTranslationContext::tr("The transformation matrix in front of the object cannot be inverted.");
            return false;
        }

        if (!bakeRuns(session, model, baked, errorText))
        {
            return false;
        }

        PDFContentStatePropertySet overridden = model->getOverriddenProperties();
        for (const auto& item : baked)
        {
            overridden.remove(item.first);
            (*remaining)->properties.erase(item.first);
        }

        if (!keys)
        {
            *model = model->transformed(override->transform).withOverride(inverse * model->getMatrix(), PDFContentStatePropertySet());
            remaining->reset();
        }
        else
        {
            *model = model->withOverride(model->getMatrix(), overridden);
            if ((*remaining)->isEmpty())
            {
                remaining->reset();
            }
        }
        return true;
    }

    /// A glyph of the model is shown in a rendering mode 4 - 7 of a font other than Type 3 (ISO 32000-2, 9.3.6):
    /// the text object adds to the clipping path
    static bool isClipping(const PDFContentTextModel& model)
    {
        for (const PDFContentTextModelItem& item : model.getItems())
        {
            if (item.isGlyph() && item.run < model.getRuns().size() && isClippingRun(model.getRuns()[item.run]))
            {
                return true;
            }
        }
        return false;
    }

    // ---- /ToUnicode (ISO 32000-2, 9.10.3; R9-10) ----

    /// A destination of a /ToUnicode: the text as UTF-16BE
    static QByteArray toUtf16(const QString& text)
    {
        QByteArray value;
        for (const QChar character : text)
        {
            value.append(char((character.unicode() >> 8) & 0xFF));
            value.append(char(character.unicode() & 0xFF));
        }
        return value;
    }

    static QByteArray toHex(const QByteArray& bytes)
    {
        return "<" + bytes.toHex().toUpper() + ">";
    }

    /// The bytes of a code as a big-endian number of \p size bytes
    static QByteArray toCodeBytes(quint64 value, qsizetype size)
    {
        QByteArray bytes(size, '\0');
        for (qsizetype i = size - 1; i >= 0; --i)
        {
            bytes[i] = char(value & 0xFF);
            value >>= 8;
        }
        return bytes;
    }

    static quint64 toCodeValue(const QByteArray& bytes)
    {
        quint64 value = 0;
        for (const char byte : bytes)
        {
            value = (value << 8) | quint8(byte);
        }
        return value;
    }

    /// A destination string of a range moved by \p offset codes: the last code unit of a destination of one code unit
    /// (as readers take a range of one code unit), else the last byte (9.10.3); an empty result, when it overflows
    static QByteArray shiftDestination(QByteArray destination, quint64 offset)
    {
        if (destination.size() == 2)
        {
            const quint64 value = toCodeValue(destination) + offset;
            return value <= 0xFFFF ? toCodeBytes(value, 2) : QByteArray();
        }
        if (destination.isEmpty() || quint64(quint8(destination.back())) + offset > 255)
        {
            return QByteArray();
        }
        destination.back() = char(quint8(destination.back()) + offset);
        return destination;
    }

    /// An existing /ToUnicode with the mapping of one code replaced (R9-10, R9-18): every bfchar entry of the code
    /// is dropped, a bfrange, which covers it, is split around it, every other mapping is kept as it is (a range
    /// stays a range), and one bfchar entry of the code is added. The code space ranges and usecmap are kept. So
    /// the map has no duplicate of the code - the readers, which take the first, and those, which take the last
    /// definition of a code, read the same value.
    /// Bound of the work: the tokens of the map (each read once; a range is never expanded).
    /// \returns false for a map, which cannot be read (a token, which is no code, the end of the data inside of
    ///          a section)
    static bool replaceUnicodeEntry(const QByteArray& data, const QByteArray& codeBytes, const QString& unicode, QByteArray* result)
    {
        using Token = PDFLexicalAnalyzer::Token;
        using TokenType = PDFLexicalAnalyzer::TokenType;

        struct Range
        {
            QByteArray low;
            QByteArray high;
            std::vector<QByteArray> destinations;   ///< One string (the destination of the first code), or the array form
            bool isArray = false;
        };

        std::vector<std::pair<QByteArray, QByteArray>> codeSpaces;
        std::vector<QByteArray> usedMaps;
        std::vector<std::pair<QByteArray, QByteArray>> characters;
        std::vector<Range> ranges;

        try
        {
            PDFLexicalAnalyzer parser(data.constBegin(), data.constEnd());
            Token previous;
            auto fetchString = [&parser](QByteArray* value)
            {
                const Token token = parser.fetch();
                if (token.type != TokenType::String)
                {
                    return false;
                }
                *value = token.data.toByteArray();
                return true;
            };
            auto isEnd = [](const Token& token, const char* command)
            {
                return token.type == TokenType::Command && token.data.toByteArray() == command;
            };

            while (!parser.isAtEnd())
            {
                const Token token = parser.fetch();
                if (token.type == TokenType::EndOfFile)
                {
                    break;
                }

                if (token.type == TokenType::Command)
                {
                    const QByteArray command = token.data.toByteArray();
                    if (command == "usecmap" && previous.type == TokenType::Name)
                    {
                        usedMaps.push_back(previous.data.toByteArray());
                    }
                    else if (command == "begincodespacerange" || command == "beginbfchar" || command == "beginbfrange")
                    {
                        const char* end = command == "begincodespacerange" ? "endcodespacerange" : command == "beginbfchar" ? "endbfchar" : "endbfrange";
                        while (true)
                        {
                            const Token first = parser.fetch();
                            if (isEnd(first, end))
                            {
                                break;
                            }
                            if (first.type != TokenType::String)
                            {
                                return false;
                            }

                            const QByteArray low = first.data.toByteArray();
                            QByteArray second;
                            if (command == "beginbfrange")
                            {
                                Range range;
                                range.low = low;
                                if (!fetchString(&range.high))
                                {
                                    return false;
                                }
                                const Token destination = parser.fetch();
                                if (destination.type == TokenType::ArrayStart)
                                {
                                    range.isArray = true;
                                    while (true)
                                    {
                                        const Token item = parser.fetch();
                                        if (item.type == TokenType::ArrayEnd)
                                        {
                                            break;
                                        }
                                        if (item.type != TokenType::String)
                                        {
                                            return false;
                                        }
                                        range.destinations.push_back(item.data.toByteArray());
                                    }
                                }
                                else if (destination.type == TokenType::String)
                                {
                                    range.destinations.push_back(destination.data.toByteArray());
                                }
                                else
                                {
                                    return false;
                                }
                                ranges.push_back(std::move(range));
                            }
                            else
                            {
                                if (!fetchString(&second))
                                {
                                    return false;
                                }
                                (command == "begincodespacerange" ? codeSpaces : characters).emplace_back(low, second);
                            }
                        }
                    }
                }
                previous = token;
            }
        }
        catch (const PDFException&)
        {
            return false;
        }

        const quint64 code = toCodeValue(codeBytes);
        const qsizetype codeSize = codeBytes.size();

        // The mappings of the code leave the map
        std::vector<std::pair<QByteArray, QByteArray>> newCharacters;
        for (std::pair<QByteArray, QByteArray>& character : characters)
        {
            if (character.first != codeBytes)
            {
                newCharacters.push_back(std::move(character));
            }
        }

        std::vector<Range> newRanges;
        for (Range& range : ranges)
        {
            const quint64 low = toCodeValue(range.low);
            const quint64 high = toCodeValue(range.high);
            if (range.low.size() != codeSize || code < low || code > high || range.destinations.empty())
            {
                newRanges.push_back(std::move(range));
                continue;
            }

            // [low, code - 1] and [code + 1, high]
            if (code > low)
            {
                Range part;
                part.low = range.low;
                part.high = toCodeBytes(code - 1, codeSize);
                part.isArray = range.isArray;
                part.destinations = range.isArray ? std::vector<QByteArray>(range.destinations.begin(), range.destinations.begin() + qsizetype(std::min<quint64>(code - low, range.destinations.size())))
                                                  : range.destinations;
                if (!part.destinations.empty())
                {
                    newRanges.push_back(std::move(part));
                }
            }
            if (code < high)
            {
                Range part;
                part.low = toCodeBytes(code + 1, codeSize);
                part.high = range.high;
                part.isArray = range.isArray;
                if (range.isArray)
                {
                    if (code + 1 - low < range.destinations.size())
                    {
                        part.destinations.assign(range.destinations.begin() + qsizetype(code + 1 - low), range.destinations.end());
                    }
                }
                else
                {
                    const QByteArray shifted = shiftDestination(range.destinations.front(), code + 1 - low);
                    if (!shifted.isEmpty())
                    {
                        part.destinations.push_back(shifted);
                    }
                }
                if (!part.destinations.empty())
                {
                    newRanges.push_back(std::move(part));
                }
            }
        }
        newCharacters.emplace_back(codeBytes, toUtf16(unicode));

        QByteArray map;
        map.append("/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n");
        map.append("/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n");
        map.append("/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n");
        for (const QByteArray& usedMap : usedMaps)
        {
            map.append(PDFContentStreamText::formatName(usedMap) + " usecmap\n");
        }
        if (codeSpaces.empty())
        {
            codeSpaces.emplace_back(QByteArray(codeSize, '\0'), QByteArray(codeSize, '\xFF'));
        }

        constexpr size_t SECTION = 100;
        for (size_t first = 0; first < codeSpaces.size(); first += SECTION)
        {
            const size_t count = std::min(SECTION, codeSpaces.size() - first);
            map.append(QByteArray::number(qulonglong(count)) + " begincodespacerange\n");
            for (size_t i = first; i < first + count; ++i)
            {
                map.append(toHex(codeSpaces[i].first) + " " + toHex(codeSpaces[i].second) + "\n");
            }
            map.append("endcodespacerange\n");
        }
        for (size_t first = 0; first < newCharacters.size(); first += SECTION)
        {
            const size_t count = std::min(SECTION, newCharacters.size() - first);
            map.append(QByteArray::number(qulonglong(count)) + " beginbfchar\n");
            for (size_t i = first; i < first + count; ++i)
            {
                map.append(toHex(newCharacters[i].first) + " " + toHex(newCharacters[i].second) + "\n");
            }
            map.append("endbfchar\n");
        }
        for (size_t first = 0; first < newRanges.size(); first += SECTION)
        {
            const size_t count = std::min(SECTION, newRanges.size() - first);
            map.append(QByteArray::number(qulonglong(count)) + " beginbfrange\n");
            for (size_t i = first; i < first + count; ++i)
            {
                const Range& range = newRanges[i];
                map.append(toHex(range.low) + " " + toHex(range.high) + " ");
                if (range.isArray)
                {
                    map.append("[");
                    for (size_t j = 0; j < range.destinations.size(); ++j)
                    {
                        map.append((j > 0 ? " " : "") + toHex(range.destinations[j]));
                    }
                    map.append("]\n");
                }
                else
                {
                    map.append(toHex(range.destinations.front()) + "\n");
                }
            }
            map.append("endbfrange\n");
        }
        map.append("endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n");

        *result = std::move(map);
        return true;
    }

    /// The argument of rewrite / replaceChildren, which gives the node \p override as its own override
    static std::optional<std::optional<PDFContentStateOverride>> withOverride(const std::optional<PDFContentStateOverride>& override)
    {
        return std::optional<std::optional<PDFContentStateOverride>>(std::in_place, override);
    }

    static bool isClippingRun(const PDFContentTextRun& run)
    {
        return int(run.textState.renderingMode) >= int(TextRenderingMode::FillClip) && !run.isType3;
    }

    // ---- JSON ----

    static QJsonValue writeWrap(const std::optional<PDFContentTextWrapOptions>& wrap)
    {
        if (!wrap)
        {
            return QJsonValue();
        }

        QJsonObject object;
        object.insert(QLatin1String(PDFContentTextCommands::KEY_ENABLED), wrap->isEnabled);
        object.insert(QLatin1String(PDFContentTextCommands::KEY_WIDTH), wrap->width);
        const char* alignment = wrap->alignment == PDFContentTextAlignment::Center ? "center" : wrap->alignment == PDFContentTextAlignment::Right ? "right" : "left";
        object.insert(QLatin1String(PDFContentTextCommands::KEY_ALIGNMENT), QLatin1String(alignment));
        return object;
    }

    static bool readWrap(const QJsonObject& object, const QString& path, std::vector<QString>* errors, std::optional<PDFContentTextWrapOptions>* wrap)
    {
        const QJsonValue value = object.value(QLatin1String(PDFContentTextCommands::KEY_WRAP));
        if (value.isUndefined() || value.isNull())
        {
            wrap->reset();
            return true;
        }

        const QJsonObject wrapObject = value.toObject();
        PDFContentTextWrapOptions options;
        const QString alignment = wrapObject.value(QLatin1String(PDFContentTextCommands::KEY_ALIGNMENT)).toString(QStringLiteral("left"));
        if (!value.isObject() || !wrapObject.value(QLatin1String(PDFContentTextCommands::KEY_ENABLED)).isBool() ||
            (alignment != QLatin1String("left") && alignment != QLatin1String("center") && alignment != QLatin1String("right")))
        {
            PDFContentCommandJson::addError(errors, path, PDFContentTextCommands::KEY_WRAP, PDFContentTextCommands::tr("A wrap { \"enabled\": bool, \"width\": number, \"alignment\": \"left\" | \"center\" | \"right\" } is expected."));
            return false;
        }

        options.isEnabled = wrapObject.value(QLatin1String(PDFContentTextCommands::KEY_ENABLED)).toBool();
        options.width = wrapObject.value(QLatin1String(PDFContentTextCommands::KEY_WIDTH)).toDouble();
        options.alignment = alignment == QLatin1String("center") ? PDFContentTextAlignment::Center : alignment == QLatin1String("right") ? PDFContentTextAlignment::Right : PDFContentTextAlignment::Left;
        *wrap = options;
        return true;
    }

    static bool readSize(const QJsonObject& object, const char* key, bool isRequired, const QString& path, std::vector<QString>* errors, size_t* value)
    {
        const QJsonValue jsonValue = object.value(QLatin1String(key));
        if (jsonValue.isUndefined() && !isRequired)
        {
            return true;
        }

        PDFInteger integer = 0;
        if (!PDFContentCommandJson::readInteger(jsonValue, 0, PDFInteger(PDFContentContainer::MAXIMUM_OPERATION_COUNT) * 64, &integer))
        {
            PDFContentCommandJson::addError(errors, path, key, PDFContentTextCommands::tr("A non-negative integer is expected."));
            return false;
        }
        *value = size_t(integer);
        return true;
    }

    static bool readString(const QJsonObject& object, const char* key, const QString& path, std::vector<QString>* errors, QString* value)
    {
        const QJsonValue jsonValue = object.value(QLatin1String(key));
        if (!jsonValue.isString())
        {
            PDFContentCommandJson::addError(errors, path, key, PDFContentTextCommands::tr("A string is expected."));
            return false;
        }
        *value = jsonValue.toString();
        if (value->size() > PDFContentJson::MAXIMUM_TEXT_LENGTH)
        {
            PDFContentCommandJson::addError(errors, path, key, PDFContentTextCommands::tr("The text is longer than %Ln character(s).", nullptr, int(PDFContentJson::MAXIMUM_TEXT_LENGTH)));
            return false;
        }
        return true;
    }

    static bool readOptionalReal(const QJsonObject& object, const char* key, const QString& path, std::vector<QString>* errors, std::optional<PDFReal>* value)
    {
        const QJsonValue jsonValue = object.value(QLatin1String(key));
        if (jsonValue.isUndefined())
        {
            return true;
        }
        PDFReal real = 0.0;
        if (!PDFContentCommandJson::readReal(jsonValue, &real))
        {
            PDFContentCommandJson::addError(errors, path, key, PDFContentTextCommands::tr("A finite number is expected."));
            return false;
        }
        *value = real;
        return true;
    }

    static bool readOptionalColor(const QJsonObject& object, const char* key, const QString& path, std::vector<QString>* errors, std::optional<PDFContentColorValue>* value)
    {
        const QJsonValue jsonValue = object.value(QLatin1String(key));
        if (jsonValue.isUndefined())
        {
            return true;
        }
        QString errorText;
        const std::optional<PDFContentColorValue> color = PDFContentJson::readColor(jsonValue, &errorText);
        if (!color)
        {
            PDFContentCommandJson::addError(errors, path, key, errorText.isEmpty() ? PDFContentTextCommands::tr("A color is expected.") : errorText);
            return false;
        }
        *value = *color;
        return true;
    }

    static void writeFont(const PDFContentFontRequest& font, QJsonObject* object)
    {
        if (!font.family.isEmpty())
        {
            object->insert(QLatin1String(PDFContentTextCommands::KEY_FONT_FAMILY), font.family);
            object->insert(QLatin1String(PDFContentTextCommands::KEY_BOLD), font.isBold);
            object->insert(QLatin1String(PDFContentTextCommands::KEY_ITALIC), font.isItalic);
        }
    }

    static void readFont(const QJsonObject& object, std::optional<PDFContentFontRequest>* font)
    {
        const QJsonValue family = object.value(QLatin1String(PDFContentTextCommands::KEY_FONT_FAMILY));
        if (family.isString() && !family.toString().isEmpty())
        {
            PDFContentFontRequest request;
            request.family = family.toString().left(256);
            request.isBold = object.value(QLatin1String(PDFContentTextCommands::KEY_BOLD)).toBool();
            request.isItalic = object.value(QLatin1String(PDFContentTextCommands::KEY_ITALIC)).toBool();
            *font = request;
        }
    }
};

/// EditText: replace_text, set_text
class PDFContentReplaceTextCommand : public PDFContentModelCommand
{
public:
    using TextHelper = PDFContentTextCommandHelper;

    explicit PDFContentReplaceTextCommand(PDFContentNodeReference text, size_t first, size_t count, QString newText, std::optional<PDFContentTextWrapOptions> wrap, bool isSetText, bool isLineStart = false) :
        m_text(text),
        m_first(first),
        m_count(count),
        m_newText(std::move(newText)),
        m_wrap(wrap),
        m_isSetText(isSetText),
        m_isLineStart(isLineStart && !isSetText)
    {
        setPlace(nullptr, m_text.container);
    }

    virtual QString getText() const override
    {
        if (m_isSetText)
        {
            return PDFContentTextCommands::tr("Set Text");
        }
        if (m_newText.isEmpty())
        {
            return PDFContentTextCommands::tr("Delete Text");
        }
        return m_count == 0 ? PDFContentTextCommands::tr("Type Text") : PDFContentTextCommands::tr("Replace Text");
    }

    virtual QByteArray getType() const override { return m_isSetText ? PDFContentCommandFactory::TYPE_SET_TEXT : PDFContentCommandFactory::TYPE_REPLACE_TEXT; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_text));
        if (!m_isSetText)
        {
            object.insert(QLatin1String(PDFContentTextCommands::KEY_FIRST), qint64(m_first));
            object.insert(QLatin1String(PDFContentTextCommands::KEY_COUNT), qint64(m_count));
        }
        object.insert(QLatin1String(PDFContentTextCommands::KEY_TEXT), m_newText);
        if (m_wrap)
        {
            object.insert(QLatin1String(PDFContentTextCommands::KEY_WRAP), TextHelper::writeWrap(m_wrap));
        }
        if (m_isLineStart)
        {
            // FX10: written only when set (an older script has no key: the place is the end of the line before)
            object.insert(QLatin1String(PDFContentTextCommands::KEY_LINE_START), true);
        }
        return object;
    }

    virtual bool mergeWith(const PDFContentCommand& next) override
    {
        const PDFContentReplaceTextCommand* other = dynamic_cast<const PDFContentReplaceTextCommand*>(&next);
        if (!other || other->m_text != m_text || m_isSetText || other->m_isSetText || !(other->m_wrap == m_wrap) || other->m_isLineStart)
        {
            return false;
        }

        const bool isTyping = m_count == 0 && other->m_count == 0 && !m_newText.isEmpty() && !other->m_newText.isEmpty() &&
                              other->m_first == m_end && !m_newText.back().isSpace() && !other->m_newText.contains(QChar(u'\n'));
        const bool isBackspace = m_newText.isEmpty() && other->m_newText.isEmpty() && other->m_first + other->m_count == m_first;
        const bool isDelete = m_newText.isEmpty() && other->m_newText.isEmpty() && other->m_first == m_first;
        if (!isTyping && !isBackspace && !isDelete)
        {
            return false;
        }

        if (!mergeResult(*other))
        {
            return false;
        }

        if (isTyping)
        {
            m_newText += other->m_newText;
            m_end = other->m_end;
        }
        else if (isBackspace)
        {
            m_first = other->m_first;
            m_count += other->m_count;
            m_end = m_first;
        }
        else
        {
            m_count += other->m_count;
        }
        return true;
    }

    static PDFContentCommandPointer fromJsonReplace(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        return fromJson(false, object, session, path, errors);
    }

    static PDFContentCommandPointer fromJsonSet(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        return fromJson(true, object, session, path, errors);
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        QString text;
        if (!TextHelper::normalizeText(m_newText, &text, errorText) || !TextHelper::checkWrap(m_wrap, errorText))
        {
            return false;
        }

        Work::Container* container = nullptr;
        PDFContentNodePointer node;
        PDFContentTextModel model;
        if (!TextHelper::getText(work, m_text, &container, &node, &model, true, errorText))
        {
            return false;
        }
        setPlace(work.getSession(), m_text.container);

        size_t first = m_first;
        size_t count = m_count;
        if (m_isSetText)
        {
            first = 0;
            count = model.getItemCount();
        }

        if (first > model.getItemCount() || count > model.getItemCount() - first)
        {
            *errorText = PDFContentTextCommands::tr("The range is not inside of the text.");
            return false;
        }

        if (count == 0 && text.isEmpty())
        {
            *errorText = PDFContentTextCommands::tr("There is nothing to change.");
            setRefusedAsUnchanged(true);
            return false;
        }

        const bool isWrapped = m_wrap && m_wrap->isEnabled;
        const PDFReal lineWidth = isWrapped ? TextHelper::getLineWidth(model, m_wrap->width) : 0.0;
        const int alignment = isWrapped ? TextHelper::getAlignment(m_wrap->alignment) : 0;
        const PDFReal left = isWrapped ? model.getBlockLeft(lineWidth, alignment) : 0.0;

        // R12-1: the range and its new text in one step - a range, which begins a line, keeps its line
        PDFContentTextModel changed = model;
        std::vector<size_t> ends;
        if (!TextHelper::typeTexts(work.getSession(), &changed, { TextHelper::TypedText{ first, count, text, m_isLineStart } }, &ends, errorText))
        {
            return false;
        }
        const size_t end = ends.front();

        if (isWrapped)
        {
            changed = changed.wrapped(lineWidth, alignment, left);
        }

        changed = TextHelper::updateActualTexts(work.getSession(), *container->source, model, changed, first, count);
        if (!TextHelper::rewrite(work, container, m_text.node, changed, std::nullopt, errorText))
        {
            return false;
        }

        m_end = end;
        return true;
    }

private:
    static PDFContentCommandPointer fromJson(bool isSetText, const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        bool result = isSetText ? Json::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentTextCommands::KEY_TEXT, PDFContentTextCommands::KEY_WRAP }, path, errors)
                                : Json::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentTextCommands::KEY_FIRST, PDFContentTextCommands::KEY_COUNT, PDFContentTextCommands::KEY_TEXT, PDFContentTextCommands::KEY_WRAP, PDFContentTextCommands::KEY_LINE_START }, path, errors);

        PDFContentNodeReference text;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &text) && result;

        size_t first = 0;
        size_t count = 0;
        if (!isSetText)
        {
            result = TextHelper::readSize(object, PDFContentTextCommands::KEY_FIRST, true, path, errors, &first) && result;
            result = TextHelper::readSize(object, PDFContentTextCommands::KEY_COUNT, false, path, errors, &count) && result;
        }

        QString newText;
        result = TextHelper::readString(object, PDFContentTextCommands::KEY_TEXT, path, errors, &newText) && result;

        std::optional<PDFContentTextWrapOptions> wrap;
        result = TextHelper::readWrap(object, path, errors, &wrap) && result;

        // FX10: "lineStart" is optional (false when missing - the form of the scripts before it)
        bool isLineStart = false;
        const QJsonValue lineStart = object.value(QLatin1String(PDFContentTextCommands::KEY_LINE_START));
        if (!isSetText && !lineStart.isUndefined())
        {
            if (!lineStart.isBool())
            {
                errors->push_back(PDFContentTextCommands::tr("%1.%2: a value true or false is expected.").arg(path, QLatin1String(PDFContentTextCommands::KEY_LINE_START)));
                result = false;
            }
            isLineStart = lineStart.toBool();
        }

        if (!result)
        {
            return nullptr;
        }
        return isSetText ? PDFContentTextCommands::createSetText(text, newText, wrap) : PDFContentTextCommands::createReplaceText(text, first, count, newText, wrap, isLineStart);
    }

    static bool registerTypes()
    {
        bool result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_REPLACE_TEXT, &PDFContentReplaceTextCommand::fromJsonReplace);
        result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_TEXT, &PDFContentReplaceTextCommand::fromJsonSet) && result;
        return result;
    }

    static const bool s_isRegistered;

    PDFContentNodeReference m_text;
    size_t m_first = 0;
    size_t m_count = 0;
    QString m_newText;
    std::optional<PDFContentTextWrapOptions> m_wrap;
    bool m_isSetText = false;
    bool m_isLineStart = false;         ///< FX10: a position on a line boundary is the start of the next line (the caret there)
    size_t m_end = 0;                   ///< The position behind the typed text after apply (the merge of typing)
};

const bool PDFContentReplaceTextCommand::s_isRegistered = PDFContentReplaceTextCommand::registerTypes();

/// EditText: join_lines (the inverse of Enter, PDFContentTextModel::joinedLine)
class PDFContentJoinLinesCommand : public PDFContentModelCommand
{
public:
    using TextHelper = PDFContentTextCommandHelper;

    explicit PDFContentJoinLinesCommand(PDFContentNodeReference text, size_t position, std::optional<PDFContentTextWrapOptions> wrap) :
        m_text(text),
        m_position(position),
        m_wrap(wrap)
    {
        setPlace(nullptr, m_text.container);
    }

    virtual QString getText() const override { return PDFContentTextCommands::tr("Join Lines"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_JOIN_LINES; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_text));
        object.insert(QLatin1String(PDFContentTextCommands::KEY_POSITION), qint64(m_position));
        if (m_wrap)
        {
            object.insert(QLatin1String(PDFContentTextCommands::KEY_WRAP), TextHelper::writeWrap(m_wrap));
        }
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentTextCommands::KEY_POSITION, PDFContentTextCommands::KEY_WRAP }, path, errors);

        PDFContentNodeReference text;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &text) && result;

        size_t position = 0;
        result = TextHelper::readSize(object, PDFContentTextCommands::KEY_POSITION, true, path, errors, &position) && result;

        std::optional<PDFContentTextWrapOptions> wrap;
        result = TextHelper::readWrap(object, path, errors, &wrap) && result;

        return result ? PDFContentTextCommands::createJoinLines(text, position, wrap) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!TextHelper::checkWrap(m_wrap, errorText))
        {
            return false;
        }

        Work::Container* container = nullptr;
        PDFContentNodePointer node;
        PDFContentTextModel model;
        if (!TextHelper::getText(work, m_text, &container, &node, &model, true, errorText))
        {
            return false;
        }
        setPlace(work.getSession(), m_text.container);

        // The start of a line other than the first one (the line break between it and the line before is removed)
        const std::vector<PDFContentTextLine>& lines = model.getLines();
        const bool isLineStart = m_position < model.getItemCount() && model.getItems()[m_position].line > 0 &&
                                 model.getItems()[m_position].line < lines.size() && lines[model.getItems()[m_position].line].firstItem == m_position;
        if (!isLineStart)
        {
            *errorText = PDFContentTextCommands::tr("There is no line break here.");
            setRefusedAsUnchanged(true);
            return false;
        }

        const bool isWrapped = m_wrap && m_wrap->isEnabled;
        const PDFReal lineWidth = isWrapped ? TextHelper::getLineWidth(model, m_wrap->width) : 0.0;
        const int alignment = isWrapped ? TextHelper::getAlignment(m_wrap->alignment) : 0;
        const PDFReal left = isWrapped ? model.getBlockLeft(lineWidth, alignment) : 0.0;

        PDFContentTextModel changed = model.joinedLine(m_position);
        if (changed.getLines().size() >= lines.size())
        {
            // A line, whose matrix cannot be inverted, is not joined
            *errorText = PDFContentTextCommands::tr("The lines cannot be joined.");
            return false;
        }

        if (isWrapped)
        {
            changed = changed.wrapped(lineWidth, alignment, left);
        }
        return TextHelper::rewrite(work, container, m_text.node, changed, std::nullopt, errorText);
    }

private:
    static const bool s_isRegistered;

    PDFContentNodeReference m_text;
    size_t m_position = 0;
    std::optional<PDFContentTextWrapOptions> m_wrap;
};

const bool PDFContentJoinLinesCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_JOIN_LINES, &PDFContentJoinLinesCommand::fromJson);

/// SetTextProperties
class PDFContentSetTextPropertiesCommand : public PDFContentModelCommand
{
public:
    using TextHelper = PDFContentTextCommandHelper;

    explicit PDFContentSetTextPropertiesCommand(PDFContentNodeReference text, size_t first, size_t count, PDFContentTextProperties properties) :
        m_text(text),
        m_first(first),
        m_count(count),
        m_properties(std::move(properties))
    {
        setPlace(nullptr, m_text.container);
    }

    virtual QString getText() const override { return PDFContentTextCommands::tr("Change Text Properties"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_SET_TEXT_PROPERTIES; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_text));
        object.insert(QLatin1String(PDFContentTextCommands::KEY_FIRST), qint64(m_first));
        object.insert(QLatin1String(PDFContentTextCommands::KEY_COUNT), qint64(m_count));
        const auto insertReal = [&object](const char* key, const std::optional<PDFReal>& value)
        {
            if (value)
            {
                object.insert(QLatin1String(key), *value);
            }
        };
        insertReal(PDFContentTextCommands::KEY_FONT_SIZE, m_properties.fontSize);
        insertReal(PDFContentTextCommands::KEY_CHARACTER_SPACING, m_properties.characterSpacing);
        insertReal(PDFContentTextCommands::KEY_WORD_SPACING, m_properties.wordSpacing);
        insertReal(PDFContentTextCommands::KEY_HORIZONTAL_SCALING, m_properties.horizontalScaling);
        insertReal(PDFContentTextCommands::KEY_RISE, m_properties.rise);
        insertReal(PDFContentTextCommands::KEY_LEADING, m_properties.leading);
        if (m_properties.renderingMode)
        {
            object.insert(QLatin1String(PDFContentTextCommands::KEY_RENDERING_MODE), int(*m_properties.renderingMode));
        }
        if (m_properties.fillColor)
        {
            object.insert(QLatin1String(PDFContentTextCommands::KEY_FILL_COLOR), PDFContentJson::writeColor(*m_properties.fillColor));
        }
        if (m_properties.strokeColor)
        {
            object.insert(QLatin1String(PDFContentTextCommands::KEY_STROKE_COLOR), PDFContentJson::writeColor(*m_properties.strokeColor));
        }
        if (m_properties.font)
        {
            TextHelper::writeFont(*m_properties.font, &object);
        }
        if (m_properties.wrap)
        {
            object.insert(QLatin1String(PDFContentTextCommands::KEY_WRAP), TextHelper::writeWrap(m_properties.wrap));
        }
        return object;
    }

    virtual bool mergeWith(const PDFContentCommand& next) override
    {
        // A dragged value: the next change of the same properties of the same range
        const PDFContentSetTextPropertiesCommand* other = dynamic_cast<const PDFContentSetTextPropertiesCommand*>(&next);
        if (!other || other->m_text != m_text || other->m_first != m_first || other->m_count != m_count || m_properties.font || other->m_properties.font ||
            m_properties.wrap || other->m_properties.wrap)
        {
            return false;
        }

        const PDFContentTextProperties& a = m_properties;
        const PDFContentTextProperties& b = other->m_properties;
        const bool isSameKeys = a.fontSize.has_value() == b.fontSize.has_value() && a.characterSpacing.has_value() == b.characterSpacing.has_value() &&
                                a.wordSpacing.has_value() == b.wordSpacing.has_value() && a.horizontalScaling.has_value() == b.horizontalScaling.has_value() &&
                                a.rise.has_value() == b.rise.has_value() && a.leading.has_value() == b.leading.has_value() &&
                                a.renderingMode.has_value() == b.renderingMode.has_value() &&
                                a.fillColor.has_value() == b.fillColor.has_value() && a.strokeColor.has_value() == b.strokeColor.has_value();
        if (!isSameKeys || !mergeResult(*other))
        {
            return false;
        }

        m_properties = other->m_properties;
        return true;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentTextCommands;
        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Keys::KEY_FIRST, Keys::KEY_COUNT, Keys::KEY_FONT_SIZE, Keys::KEY_CHARACTER_SPACING,
                                                Keys::KEY_WORD_SPACING, Keys::KEY_HORIZONTAL_SCALING, Keys::KEY_RISE, Keys::KEY_LEADING, Keys::KEY_RENDERING_MODE,
                                                Keys::KEY_FILL_COLOR, Keys::KEY_STROKE_COLOR, Keys::KEY_FONT_FAMILY, Keys::KEY_BOLD, Keys::KEY_ITALIC, Keys::KEY_WRAP }, path, errors);

        PDFContentNodeReference text;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &text) && result;

        size_t first = 0;
        size_t count = 0;
        result = TextHelper::readSize(object, Keys::KEY_FIRST, true, path, errors, &first) && result;
        result = TextHelper::readSize(object, Keys::KEY_COUNT, true, path, errors, &count) && result;

        PDFContentTextProperties properties;
        result = TextHelper::readOptionalReal(object, Keys::KEY_FONT_SIZE, path, errors, &properties.fontSize) && result;
        result = TextHelper::readOptionalReal(object, Keys::KEY_CHARACTER_SPACING, path, errors, &properties.characterSpacing) && result;
        result = TextHelper::readOptionalReal(object, Keys::KEY_WORD_SPACING, path, errors, &properties.wordSpacing) && result;
        result = TextHelper::readOptionalReal(object, Keys::KEY_HORIZONTAL_SCALING, path, errors, &properties.horizontalScaling) && result;
        result = TextHelper::readOptionalReal(object, Keys::KEY_RISE, path, errors, &properties.rise) && result;
        result = TextHelper::readOptionalReal(object, Keys::KEY_LEADING, path, errors, &properties.leading) && result;
        result = TextHelper::readOptionalColor(object, Keys::KEY_FILL_COLOR, path, errors, &properties.fillColor) && result;
        result = TextHelper::readOptionalColor(object, Keys::KEY_STROKE_COLOR, path, errors, &properties.strokeColor) && result;
        result = TextHelper::readWrap(object, path, errors, &properties.wrap) && result;
        TextHelper::readFont(object, &properties.font);

        const QJsonValue mode = object.value(QLatin1String(Keys::KEY_RENDERING_MODE));
        if (!mode.isUndefined())
        {
            PDFInteger value = 0;
            if (!Json::readInteger(mode, 0, 7, &value))
            {
                Json::addError(errors, path, Keys::KEY_RENDERING_MODE, Keys::tr("A text rendering mode 0 - 7 is expected."));
                result = false;
            }
            properties.renderingMode = TextRenderingMode(value);
        }

        return result ? PDFContentTextCommands::createSetTextProperties(text, first, count, std::move(properties)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        const PDFContentTextProperties& properties = m_properties;
        if (properties.isEmpty())
        {
            *errorText = PDFContentTextCommands::tr("There is nothing to change.");
            setRefusedAsUnchanged(true);
            return false;
        }

        for (const std::optional<PDFReal>& value : { properties.fontSize, properties.characterSpacing, properties.wordSpacing, properties.horizontalScaling, properties.rise, properties.leading })
        {
            if (value && !std::isfinite(*value))
            {
                *errorText = PDFContentTextCommands::tr("A property of the text is not a finite number.");
                return false;
            }
        }
        if (properties.leading && !(*properties.leading > 0.0))
        {
            *errorText = PDFContentTextCommands::tr("The line spacing must be positive.");
            return false;
        }
        if ((properties.fontSize && *properties.fontSize == 0.0) || (properties.horizontalScaling && !(*properties.horizontalScaling > 0.0)))
        {
            *errorText = PDFContentTextCommands::tr("The font size must not be 0 and the horizontal scaling must be positive.");
            return false;
        }
        if ((properties.fillColor && !TextHelper::isDeviceColor(*properties.fillColor)) || (properties.strokeColor && !TextHelper::isDeviceColor(*properties.strokeColor)))
        {
            *errorText = PDFContentTextCommands::tr("Only a gray, RGB or CMYK color can be set to a text.");
            return false;
        }
        if (!TextHelper::checkWrap(properties.wrap, errorText))
        {
            return false;
        }

        Work::Container* container = nullptr;
        PDFContentNodePointer node;
        PDFContentTextModel model;
        if (!TextHelper::getText(work, m_text, &container, &node, &model, true, errorText))
        {
            return false;
        }
        setPlace(work.getSession(), m_text.container);

        // R9-2: a property, which the own override of the text holds (set for the whole text, its operators inside
        // suppressed), and which this command sets for a part, leaves the override - every run gets the value of the
        // override, the range gets the new one below
        PDFContentStatePropertySet keys;
        const std::pair<bool, Property> keyOfProperty[] = { { properties.fillColor.has_value(), Property::FillColor },
                                                            { properties.strokeColor.has_value(), Property::StrokeColor },
                                                            { properties.renderingMode.has_value(), Property::TextRenderingMode },
                                                            { properties.fontSize.has_value() || properties.font.has_value(), Property::Font },
                                                            { properties.characterSpacing.has_value(), Property::CharacterSpacing },
                                                            { properties.wordSpacing.has_value(), Property::WordSpacing },
                                                            { properties.horizontalScaling.has_value(), Property::HorizontalScaling },
                                                            { properties.rise.has_value(), Property::TextRise },
                                                            { properties.leading.has_value(), Property::Leading } };
        for (const auto& item : keyOfProperty)
        {
            if (item.first)
            {
                keys.insert(item.second);
            }
        }

        std::optional<PDFContentStateOverride> override;
        if (!TextHelper::bakeOverride(work.getSession(), node->getOverride(), &model, &keys, &override, errorText))
        {
            return false;
        }

        const size_t first = std::min(m_first, model.getItemCount());
        const size_t end = first + std::min(m_count, model.getItemCount() - first);

        const PDFContentTextRangeState rangeState = model.getRangeState(first, end - first);
        if (properties.renderingMode && rangeState.hasType3)
        {
            *errorText = PDFContentTextCommands::tr("The rendering mode has no effect on a text in a Type 3 font.");
            return false;
        }

        const bool isWrapped = properties.wrap && properties.wrap->isEnabled;
        const PDFReal lineWidth = isWrapped ? TextHelper::getLineWidth(model, properties.wrap->width) : 0.0;
        const int alignment = isWrapped ? TextHelper::getAlignment(properties.wrap->alignment) : 0;
        const PDFReal left = isWrapped ? model.getBlockLeft(lineWidth, alignment) : 0.0;

        // The runs of the range get the new values (a run outside of the range stays)
        PDFContentTextProperties runProperties = properties;
        runProperties.font.reset();
        runProperties.wrap.reset();

        std::vector<PDFContentTextRun> runs = model.getRuns();
        std::vector<size_t> itemRuns;
        std::map<size_t, size_t> changedRuns;
        std::set<size_t> lines;
        for (size_t i = 0; i < model.getItemCount(); ++i)
        {
            const PDFContentTextModelItem& item = model.getItems()[i];
            size_t run = item.run;
            if (i >= first && i < end && !runProperties.isEmpty())
            {
                auto it = changedRuns.find(run);
                if (it == changedRuns.end())
                {
                    runs.push_back(TextHelper::changeRun(work.getSession(), model.getRuns()[run], runProperties));
                    it = changedRuns.emplace(run, runs.size() - 1).first;
                }
                run = it->second;
                lines.insert(item.line);
            }
            itemRuns.push_back(run);
        }

        PDFContentTextModel changed = model.withRuns(std::move(runs), itemRuns);

        if (properties.font && end > first)
        {
            // The glyphs of the range in fallback fonts of the system font (QE.1: an embedded TrueType subset, or a Type 3
            // font where the face cannot be embedded - pdfcontentfonts.h, contract 3)
            std::u32string codePoints;
            for (size_t i = first; i < end; ++i)
            {
                const PDFContentTextModelItem& item = changed.getItems()[i];
                if (!item.isGlyph())
                {
                    continue;
                }

                const QList<uint> values = item.text.toUcs4();
                if (values.size() != 1)
                {
                    *errorText = PDFContentTextCommands::tr("A character without a single Unicode value cannot be written in another font.");
                    return false;
                }
                codePoints.push_back(char32_t(values.front()));
            }

            const std::vector<PDFContentFallbackGlyph> glyphs = work.getSession()->getFontProvider()->encode(work.getSession(), codePoints, *properties.font);
            std::map<std::pair<size_t, PDFObjectReference>, size_t> cache;
            std::vector<size_t> newItemRuns;
            std::vector<PDFContentTextModelItem> items = changed.getItems();
            size_t glyphIndex = 0;
            for (size_t i = first; i < end; ++i)
            {
                PDFContentTextModelItem& item = items[i];
                if (!item.isGlyph())
                {
                    continue;
                }

                const PDFContentFallbackGlyph& glyph = glyphs[glyphIndex++];
                if (glyph.isEncoded)
                {
                    item.run = TextHelper::getFontRun(&changed, item.run, glyph, &cache);
                    item.codeBytes = glyph.code;
                    item.code = TextHelper::getCodeNumber(glyph.code);
                    item.cid = item.code;
                    item.width = glyph.width;
                    item.isWordSpace = false;
                    item.hasOutline = true;
                    item.outline = nullptr;
                    item.isWithoutFont = false;
                }
                else
                {
                    item.codeBytes.clear();
                    item.isWithoutFont = true;
                    item.width = 0.5;
                    item.outline = nullptr;
                }
                lines.insert(item.line);
            }

            // The items with their new codes at their places; their lines are laid out again below
            changed = changed.withItems(std::move(items));
        }

        changed = changed.relaidOutLines(std::vector<size_t>(lines.cbegin(), lines.cend()));
        if (properties.leading)
        {
            // Line spacing: every line with an item of the range (but the first line of the text) gets the distance of its
            // base line from the line before; the lines behind move with it (the items did not change their lines above)
            std::set<size_t> pitchLines;
            for (size_t i = first; i < end; ++i)
            {
                pitchLines.insert(changed.getItems()[i].line);
            }
            changed = changed.withLinePitch(std::vector<size_t>(pitchLines.cbegin(), pitchLines.cend()), *properties.leading);
        }
        if (isWrapped)
        {
            changed = changed.wrapped(lineWidth, alignment, left);
        }

        if (override && TextHelper::isClipping(changed) && !TextHelper::isClipping(model))
        {
            // R9-7: a text, which begins to add to the clipping path, has no wrap (R-1) - the rest of its own
            // override goes into the text too, so it is written in place
            const PDFContentStateOverride rest = *override;
            if (!TextHelper::bakeOverride(work.getSession(), &rest, &changed, nullptr, &override, errorText))
            {
                *errorText = PDFContentTextCommands::tr("The text was moved or changed as a whole in a way, which a text adding to the clipping path cannot keep yet.");
                return false;
            }
        }

        return TextHelper::rewrite(work, container, m_text.node, changed, std::nullopt, errorText, TextHelper::withOverride(override));
    }

private:
    static const bool s_isRegistered;

    PDFContentNodeReference m_text;
    size_t m_first = 0;
    size_t m_count = 0;
    PDFContentTextProperties m_properties;
};

const bool PDFContentSetTextPropertiesCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_TEXT_PROPERTIES, &PDFContentSetTextPropertiesCommand::fromJson);

/// AddText
class PDFContentAddTextCommand : public PDFContentModelCommand
{
public:
    using TextHelper = PDFContentTextCommandHelper;

    explicit PDFContentAddTextCommand(PDFContentNodeReference parent, PDFInteger index, QPointF origin, QString newText, PDFContentNewTextOptions options) :
        m_parent(parent),
        m_index(index),
        m_origin(origin),
        m_newText(std::move(newText)),
        m_options(std::move(options))
    {
        setPlace(nullptr, m_parent.container);
    }

    virtual QString getText() const override { return PDFContentTextCommands::tr("Add Text"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_ADD_TEXT; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_PARENT), writeId(m_parent));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_INDEX), qint64(m_index));
        object.insert(QLatin1String(PDFContentTextCommands::KEY_X), m_origin.x());
        object.insert(QLatin1String(PDFContentTextCommands::KEY_Y), m_origin.y());
        object.insert(QLatin1String(PDFContentTextCommands::KEY_TEXT), m_newText);
        object.insert(QLatin1String(PDFContentTextCommands::KEY_FONT_SIZE), m_options.fontSize);
        if (!m_options.fillColor.deviceSpace.isEmpty())
        {
            object.insert(QLatin1String(PDFContentTextCommands::KEY_FILL_COLOR), PDFContentJson::writeColor(m_options.fillColor));
        }
        TextHelper::writeFont(m_options.font, &object);
        object.insert(QLatin1String(PDFContentTextCommands::KEY_WRAP), TextHelper::writeWrap(m_options.wrap));
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentTextCommands;
        bool result = Json::checkKeys(object, { Json::KEY_PARENT, Json::KEY_INDEX, Keys::KEY_X, Keys::KEY_Y, Keys::KEY_TEXT, Keys::KEY_FONT_SIZE, Keys::KEY_FILL_COLOR,
                                                Keys::KEY_FONT_FAMILY, Keys::KEY_BOLD, Keys::KEY_ITALIC, Keys::KEY_WRAP }, path, errors);

        PDFContentNodeReference parent;
        PDFInteger index = -1;
        result = Json::readTarget(object, session, path, errors, &parent, &index) && result;

        PDFReal x = 0.0;
        PDFReal y = 0.0;
        if (!Json::readReal(object.value(QLatin1String(Keys::KEY_X)), &x) || !Json::readReal(object.value(QLatin1String(Keys::KEY_Y)), &y))
        {
            Json::addError(errors, path, Keys::KEY_X, Keys::tr("The coordinates x and y of the start of the text are expected."));
            result = false;
        }

        QString newText;
        result = TextHelper::readString(object, Keys::KEY_TEXT, path, errors, &newText) && result;

        PDFContentNewTextOptions options;
        std::optional<PDFReal> fontSize;
        result = TextHelper::readOptionalReal(object, Keys::KEY_FONT_SIZE, path, errors, &fontSize) && result;
        options.fontSize = fontSize.value_or(options.fontSize);
        std::optional<PDFContentColorValue> fillColor;
        result = TextHelper::readOptionalColor(object, Keys::KEY_FILL_COLOR, path, errors, &fillColor) && result;
        if (fillColor)
        {
            options.fillColor = *fillColor;
        }
        std::optional<PDFContentFontRequest> font;
        TextHelper::readFont(object, &font);
        if (font)
        {
            options.font = *font;
        }
        std::optional<PDFContentTextWrapOptions> wrap;
        result = TextHelper::readWrap(object, path, errors, &wrap) && result;
        if (wrap)
        {
            options.wrap = *wrap;
        }

        return result ? PDFContentTextCommands::createAddText(parent, index, QPointF(x, y), newText, std::move(options)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        QString text;
        if (!TextHelper::normalizeText(m_newText, &text, errorText) || !TextHelper::checkWrap(m_options.wrap, errorText))
        {
            return false;
        }

        if (text.isEmpty())
        {
            *errorText = PDFContentTextCommands::tr("A new text cannot be empty.");
            return false;
        }

        if (!(m_options.fontSize != 0.0) || !std::isfinite(m_options.fontSize) || !std::isfinite(m_origin.x()) || !std::isfinite(m_origin.y()))
        {
            *errorText = PDFContentTextCommands::tr("A property of the text is not a finite number.");
            return false;
        }

        PDFContentColorValue fillColor = m_options.fillColor;
        if (fillColor.deviceSpace.isEmpty())
        {
            fillColor.deviceSpace = "DeviceGray";
            fillColor.components = { 0.0 };
        }
        if (!TextHelper::isDeviceColor(fillColor))
        {
            *errorText = PDFContentTextCommands::tr("Only a gray, RGB or CMYK color can be set to a text.");
            return false;
        }

        Work::Container* container = nullptr;
        const PDFContentNodePointer parent = work.getNode(m_parent, &container, errorText);
        if (!parent)
        {
            return false;
        }
        setPlace(work.getSession(), m_parent.container);

        if (PDFContentNode::isLeafKind(parent->getKind()) || parent->getKind() == PDFContentNodeKind::TextObject || Work::isInTextObject(container, m_parent.node))
        {
            *errorText = PDFContentTextCommands::tr("A text cannot be placed there.");
            return false;
        }

        const PDFInteger appendIndex = container->source->getAppendIndex(m_parent.node);
        const PDFInteger count = Work::getChildCount(container, m_parent.node);
        const PDFInteger index = (m_index < 0 || m_index > appendIndex) ? appendIndex : m_index;
        if (index < 0 || index > count)
        {
            *errorText = PDFContentTextCommands::tr("The place of the text is not inside of its parent.");
            return false;
        }

        const State state = Work::getStateAt(container, m_parent.node, index);
        if (!state.isValid())
        {
            *errorText = PDFTranslationContext::tr("The graphics state behind the object is not known.");
            return false;
        }

        QTransform inverse;
        if (!Helper::invertMatrix(state.resolved->getCurrentTransformationMatrix(), &inverse))
        {
            *errorText = PDFTranslationContext::tr("The transformation matrix in front of the object cannot be inverted.");
            return false;
        }

        // The first glyph decides the font of the base run (a fallback font of the request)
        std::u32string codePoints;
        for (const uint value : text.toUcs4())
        {
            if (value != U'\n')
            {
                codePoints.push_back(char32_t(value));
            }
        }
        if (codePoints.empty())
        {
            codePoints.push_back(U'?');
        }

        const std::vector<PDFContentFallbackGlyph> glyphs = work.getSession()->getFontProvider()->encode(work.getSession(), std::u32string(1, codePoints.front()), m_options.font);
        if (glyphs.empty() || !glyphs.front().isEncoded)
        {
            *errorText = PDFContentTextCommands::tr("No font of the system can write the text.");
            return false;
        }

        const PDFContentFallbackGlyph& firstGlyph = glyphs.front();
        const PDFReal fontSize = m_options.fontSize;

        PDFContentTextRun run;
        run.textState.font = firstGlyph.fontPointer;
        run.textState.fontSize = fontSize;
        run.textState.leading = 0.0;
        run.fontObject = PDFObject::createReference(firstGlyph.font);
        run.isType3 = firstGlyph.fontPointer && firstGlyph.fontPointer->getFontType() == FontType::Type3;
        run.isFallback = true;
        run.state = TextHelper::createState(*state.resolved, [&work, &firstGlyph, fontSize, &fillColor](PDFPageContentProcessorState& processorState)
        {
            processorState.setTextFont(firstGlyph.fontPointer);
            processorState.setTextFontSize(fontSize);
            processorState.setTextCharacterSpacing(0.0);
            processorState.setTextWordSpacing(0.0);
            processorState.setTextHorizontalScaling(100.0);
            processorState.setTextRise(0.0);
            processorState.setTextRenderingMode(TextRenderingMode::Fill);
            TextHelper::setDeviceColor(work.getSession(), processorState, fillColor, false);
        });

        PDFContentPropertySource fontSource;
        fontSource.origin = PDFContentPropertySource::Origin::Operator;
        fontSource.object = run.fontObject;
        PDFContentPropertySource colorSource;
        colorSource.origin = PDFContentPropertySource::Origin::Operator;
        colorSource.object = PDFObject::createName(fillColor.deviceSpace);
        run.symbolicState = std::make_shared<const PDFContentSymbolicState>(state.symbolic->withSource(Property::Font, fontSource).withSource(Property::FillColor, colorSource));

        const QPointF start = inverse.map(m_origin);
        PDFContentTextModel model = PDFContentTextModel::createEmpty(state.resolved, state.symbolic, state.resolved->getCurrentTransformationMatrix(), run, QTransform::fromTranslate(start.x(), start.y()));

        size_t end = 0;
        if (!TextHelper::typeText(work.getSession(), &model, 0, text, &end, errorText))
        {
            return false;
        }

        if (m_options.wrap.isEnabled)
        {
            const PDFReal lineWidth = TextHelper::getLineWidth(model, m_options.wrap.width);
            model = model.wrapped(lineWidth, TextHelper::getAlignment(m_options.wrap.alignment), 0.0);
        }

        const PDFContentTextWriteResult result = PDFContentTextWriter::write(*container->source, model);
        if (!result.isSuccess)
        {
            *errorText = result.errorText;
            return false;
        }

        PDFContentNodeId textId;
        if (!TextHelper::insertTextObject(work, container, m_parent.node, index, state, PDFContentStateLeak(), false, result, &textId, errorText))
        {
            return false;
        }
        work.setAddedNodeAsObject(container, textId);
        return true;
    }

private:
    static const bool s_isRegistered;

    PDFContentNodeReference m_parent;
    PDFInteger m_index = -1;
    QPointF m_origin;
    QString m_newText;
    PDFContentNewTextOptions m_options;
};

const bool PDFContentAddTextCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_ADD_TEXT, &PDFContentAddTextCommand::fromJson);

/// R12-5: the boxes of the nodes between the texts of MergeTexts in a uniform grid over the box of the later texts (at
/// most MAXIMUM_CELLS x MAXIMUM_CELLS cells, about one cell per text): a later text is compared only with the boxes in
/// the cells it meets. A box outside of the area cannot cover a later text and is not kept.
/// Bound of the work: an inserted box registers into at most MAXIMUM_BOX_CELLS cells (a larger one goes to a list
/// every query reads - at worst the cost of the check without the grid), a query reads the boxes of the cells it
/// covers (at most MAXIMUM_CELLS^2 cells) and the large boxes.
class PDFContentTextCommandCoverGrid
{
public:
    static constexpr int MAXIMUM_CELLS = 256;
    static constexpr qint64 MAXIMUM_BOX_CELLS = 256;

    explicit PDFContentTextCommandCoverGrid(const QRectF& area, size_t textCount) :
        m_area(area)
    {
        const int cells = std::clamp(int(std::ceil(std::sqrt(double(std::max<size_t>(textCount, 1))))), 1, MAXIMUM_CELLS);
        m_columns = area.width() > 0.0 ? cells : 1;
        m_rows = area.height() > 0.0 ? cells : 1;
        m_cells.resize(size_t(m_columns) * size_t(m_rows));
    }

    void insert(const QRectF& box)
    {
        int column0 = 0;
        int column1 = 0;
        int row0 = 0;
        int row1 = 0;
        if (!getCells(box, &column0, &column1, &row0, &row1))
        {
            return;
        }

        // A box over many cells is kept in a list, which every query reads (the memory of the cells stays proportional
        // to the boxes; such a box tested against each later text costs what the check cost without the grid)
        if (qint64(column1 - column0 + 1) * qint64(row1 - row0 + 1) > MAXIMUM_BOX_CELLS)
        {
            m_largeBoxes.push_back(box);
            return;
        }

        const size_t index = m_boxes.size();
        m_boxes.push_back(box);
        for (int row = row0; row <= row1; ++row)
        {
            for (int column = column0; column <= column1; ++column)
            {
                m_cells[size_t(row) * size_t(m_columns) + size_t(column)].push_back(index);
            }
        }
    }

    /// A kept box intersects \p box
    bool intersects(const QRectF& box) const
    {
        int column0 = 0;
        int column1 = 0;
        int row0 = 0;
        int row1 = 0;
        if (!getCells(box, &column0, &column1, &row0, &row1))
        {
            return false;
        }

        for (const QRectF& largeBox : m_largeBoxes)
        {
            if (largeBox.intersects(box))
            {
                return true;
            }
        }

        for (int row = row0; row <= row1; ++row)
        {
            for (int column = column0; column <= column1; ++column)
            {
                for (const size_t index : m_cells[size_t(row) * size_t(m_columns) + size_t(column)])
                {
                    if (m_boxes[index].intersects(box))
                    {
                        return true;
                    }
                }
            }
        }
        return false;
    }

private:
    /// The cells a box meets inside of the area; false, when it does not meet the area
    bool getCells(const QRectF& box, int* column0, int* column1, int* row0, int* row1) const
    {
        if (!box.isValid() || m_area.isNull() || !std::isfinite(box.left()) || !std::isfinite(box.right()) ||
            !std::isfinite(box.top()) || !std::isfinite(box.bottom()) || box.right() < m_area.left() || box.left() > m_area.right() ||
            box.bottom() < m_area.top() || box.top() > m_area.bottom())
        {
            return false;
        }

        *column0 = getIndex(box.left(), m_area.left(), m_area.width(), m_columns);
        *column1 = getIndex(box.right(), m_area.left(), m_area.width(), m_columns);
        *row0 = getIndex(box.top(), m_area.top(), m_area.height(), m_rows);
        *row1 = getIndex(box.bottom(), m_area.top(), m_area.height(), m_rows);
        return true;
    }

    static int getIndex(PDFReal value, PDFReal start, PDFReal size, int count)
    {
        if (!(size > 0.0) || count <= 1)
        {
            return 0;
        }
        const PDFReal position = std::floor((value - start) / size * PDFReal(count));
        return int(std::clamp(position, 0.0, PDFReal(count - 1)));
    }

    QRectF m_area;
    int m_columns = 1;
    int m_rows = 1;
    std::vector<QRectF> m_boxes;
    std::vector<QRectF> m_largeBoxes;
    std::vector<std::vector<size_t>> m_cells;
};

/// MergeTexts, SplitText, ConvertTextToPaths: the commands over whole text objects
class PDFContentTextObjectsCommand : public PDFContentModelCommand
{
public:
    using TextHelper = PDFContentTextCommandHelper;

    enum class Operation
    {
        Merge,
        Split,
        ConvertToPaths
    };

    explicit PDFContentTextObjectsCommand(Operation operation, std::vector<PDFContentNodeReference> texts, size_t position) :
        m_operation(operation),
        m_texts(std::move(texts)),
        m_position(position)
    {
        if (!m_texts.empty())
        {
            setPlace(nullptr, m_texts.front().container);
        }
    }

    virtual QString getText() const override
    {
        switch (m_operation)
        {
            case Operation::Merge:
                return PDFContentTextCommands::tr("Merge %Ln Text(s)", nullptr, int(m_texts.size()));
            case Operation::Split:
                return PDFContentTextCommands::tr("Split Text");
            case Operation::ConvertToPaths:
                return PDFContentTextCommands::tr("Convert %Ln Text(s) to Paths", nullptr, int(m_texts.size()));
        }
        return QString();
    }

    virtual QByteArray getType() const override
    {
        switch (m_operation)
        {
            case Operation::Merge:
                return PDFContentCommandFactory::TYPE_MERGE_TEXTS;
            case Operation::Split:
                return PDFContentCommandFactory::TYPE_SPLIT_TEXT;
            case Operation::ConvertToPaths:
                return PDFContentCommandFactory::TYPE_CONVERT_TEXT_TO_PATHS;
        }
        return QByteArray();
    }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        if (m_operation == Operation::Split)
        {
            object.insert(QLatin1String(PDFContentJson::KEY_ID), m_texts.empty() ? QString() : writeId(m_texts.front()));
            object.insert(QLatin1String(PDFContentTextCommands::KEY_POSITION), qint64(m_position));
        }
        else
        {
            object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_texts));
        }
        return object;
    }

    static PDFContentCommandPointer fromJsonMerge(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        std::vector<PDFContentNodeReference> nodes;
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentCommandJson::KEY_IDS }, path, errors);
        result = PDFContentCommandJson::readNodes(object, session, path, errors, &nodes) && result;
        return result ? PDFContentTextCommands::createMergeTexts(std::move(nodes)) : nullptr;
    }

    static PDFContentCommandPointer fromJsonConvert(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        std::vector<PDFContentNodeReference> nodes;
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentCommandJson::KEY_IDS }, path, errors);
        result = PDFContentCommandJson::readNodes(object, session, path, errors, &nodes) && result;
        return result ? PDFContentTextCommands::createConvertTextToPaths(std::move(nodes)) : nullptr;
    }

    static PDFContentCommandPointer fromJsonSplit(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentTextCommands::KEY_POSITION }, path, errors);
        PDFContentNodeReference text;
        result = PDFContentCommandJson::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &text) && result;
        size_t position = 0;
        result = TextHelper::readSize(object, PDFContentTextCommands::KEY_POSITION, true, path, errors, &position) && result;
        return result ? PDFContentTextCommands::createSplitText(text, position) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        switch (m_operation)
        {
            case Operation::Merge:
                return computeMerge(work, errorText);
            case Operation::Split:
                return computeSplit(work, errorText);
            case Operation::ConvertToPaths:
                return computeConvert(work, errorText);
        }
        return false;
    }

private:
    bool computeMerge(Work& work, QString* errorText)
    {
        if (!checkNodes(m_texts, PDFContentTextCommands::tr("There is no text to merge."), errorText))
        {
            return false;
        }
        if (m_texts.size() < 2)
        {
            *errorText = PDFContentTextCommands::tr("At least two texts are needed to merge them.");
            return false;
        }

        // The texts in the order of the content; one parent
        struct Text
        {
            PDFInteger index = 0;
            PDFContentNodeReference reference;
            PDFContentTextModel model;
            QRectF boundingBox;
        };

        Work::Container* container = nullptr;
        PDFContentNodeId parentId;
        std::vector<Text> texts;
        for (const PDFContentNodeReference& reference : m_texts)
        {
            Work::Container* textContainer = nullptr;
            PDFContentNodePointer node;
            Text text;
            if (!TextHelper::getText(work, reference, &textContainer, &node, &text.model, true, errorText))
            {
                return false;
            }
            if ((container && textContainer != container) || (parentId.isValid() && node->getParentId() != parentId))
            {
                *errorText = PDFContentTextCommands::tr("Only texts of one group can be merged.");
                return false;
            }

            // R9-6: the clip of two texts is the intersection of their clips, of one text the union (9.3.6)
            if (text.model.isClipping() || TextHelper::isClipping(text.model))
            {
                *errorText = PDFContentTextCommands::tr("A text, which adds to the clipping path, cannot be merged.");
                return false;
            }

            // R9-1: the own override of each text (a move, a color of the whole text) goes into its items and runs
            std::optional<PDFContentStateOverride> override;
            if (!TextHelper::bakeOverride(work.getSession(), node->getOverride(), &text.model, nullptr, &override, errorText))
            {
                return false;
            }

            container = textContainer;
            parentId = node->getParentId();
            text.index = Work::getIndex(container, reference.node);
            text.reference = reference;
            // R12-4: the box the user sees - of the model with its override baked (its quads under its matrix)
            text.boundingBox = text.model.getDrawnBoundingBox();
            texts.push_back(std::move(text));
        }
        setPlace(work.getSession(), m_texts.front().container);

        std::sort(texts.begin(), texts.end(), [](const Text& left, const Text& right) { return left.index < right.index; });

        // R9-15: the merged text is drawn at the place of the first one, so every later text moves below the nodes
        // between - refused, when such a node paints over it. R12-4: the boxes the user sees (a sibling's box under
        // its effective override, PDFContentContainer::getDrawnBoundingBox of the version before the command).
        // R12-5: one pass over the nodes between in the order of the content; the boxes of the nodes met so far are
        // in a grid over the box of the later texts, and each later text is compared with the nodes in its cells.
        {
            const PDFContentNodePointer parent = container->editor->getNode(parentId);
            const std::vector<PDFContentNodePointer> siblings = parent ? parent->getChildren() : std::vector<PDFContentNodePointer>();
            if (texts.back().index < 0 || size_t(texts.back().index) >= siblings.size())
            {
                *errorText = PDFTranslationContext::tr("The object does not exist.");
                return false;
            }

            QRectF laterArea;
            for (size_t i = 1; i < texts.size(); ++i)
            {
                laterArea = laterArea.isNull() ? texts[i].boundingBox : laterArea.united(texts[i].boundingBox);
            }

            PDFContentTextCommandCoverGrid grid(laterArea, texts.size());
            bool hasUnknownBox = false;
            size_t nextText = 1;
            for (PDFInteger i = texts.front().index + 1; i <= texts.back().index && nextText < texts.size(); ++i)
            {
                if (texts[nextText].index == i)
                {
                    if (hasUnknownBox || grid.intersects(texts[nextText].boundingBox))
                    {
                        *errorText = PDFContentTextCommands::tr("The texts cannot be merged, because an object between them would cover the merged text.");
                        return false;
                    }
                    ++nextText;
                    continue;
                }

                const PDFContentNodePointer& sibling = siblings[size_t(i)];
                const Kind kind = sibling->getKind();
                if (kind == Kind::StateRun || kind == Kind::MarkedPoint)
                {
                    continue;
                }

                const QRectF box = container->source ? container->source->getDrawnBoundingBox(sibling->getId()) : sibling->getBoundingBox();
                if (kind == Kind::Opaque && !box.isValid())
                {
                    hasUnknownBox = true;
                }
                else if (box.isValid())
                {
                    grid.insert(box);
                }
            }
        }

        QTransform inverse;
        if (!Helper::invertMatrix(texts.front().model.getMatrix(), &inverse))
        {
            *errorText = PDFTranslationContext::tr("The transformation matrix in front of the object cannot be inverted.");
            return false;
        }

        // R12-5: all models appended in one pass (the lines computed once)
        std::vector<PDFContentTextModel> others;
        std::vector<QTransform> matrices;
        others.reserve(texts.size() - 1);
        matrices.reserve(texts.size() - 1);
        for (size_t i = 1; i < texts.size(); ++i)
        {
            matrices.push_back(texts[i].model.getMatrix() * inverse);
            others.push_back(std::move(texts[i].model));
        }
        const PDFContentTextModel merged = texts.front().model.appended(others, matrices);

        if (!TextHelper::rewrite(work, container, texts.front().reference.node, merged, std::nullopt, errorText, TextHelper::withOverride(std::nullopt)))
        {
            return false;
        }

        for (size_t i = 1; i < texts.size(); ++i)
        {
            if (!work.removeNode(container, texts[i].reference.node, errorText))
            {
                return false;
            }
        }
        return true;
    }

    bool computeSplit(Work& work, QString* errorText)
    {
        if (!checkNodes(m_texts, PDFContentTextCommands::tr("There is no text to split."), errorText))
        {
            return false;
        }

        const PDFContentNodeReference& reference = m_texts.front();
        Work::Container* container = nullptr;
        PDFContentNodePointer node;
        PDFContentTextModel model;
        if (!TextHelper::getText(work, reference, &container, &node, &model, true, errorText))
        {
            return false;
        }
        setPlace(work.getSession(), reference.container);

        if (m_position == 0 || m_position >= model.getItemCount())
        {
            *errorText = PDFContentTextCommands::tr("A text is split at a place between two of its characters.");
            return false;
        }

        // R9-6: the clip of a text is the union of its glyphs, intersected with the clip at its ET (ISO 32000-2,
        // 9.3.6) - two text objects would intersect the two parts
        if (model.isClipping() || TextHelper::isClipping(model))
        {
            *errorText = PDFContentTextCommands::tr("A text, which adds to the clipping path, cannot be split.");
            return false;
        }

        // R9-1: the own override of the text (a move, a color of the whole text) goes into both parts
        std::optional<PDFContentStateOverride> override;
        if (!TextHelper::bakeOverride(work.getSession(), node->getOverride(), &model, nullptr, &override, errorText))
        {
            return false;
        }

        // The first part ends in the state it began with, the second one leaks what the text leaked
        const PDFContentTextModel firstPart = model.extracted(0, m_position).withLeak(PDFContentStateLeak());
        const PDFContentTextModel secondPart = model.extracted(m_position, model.getItemCount() - m_position);
        const PDFContentStateLeak leak = node->getLeak();
        const PDFContentNodeId parentId = node->getParentId();
        const PDFInteger index = Work::getIndex(container, reference.node);
        const State state{ node->getState(), node->getSymbolicState() };
        const bool hasClipEffect = false;

        const PDFContentTextWriteResult secondResult = PDFContentTextWriter::write(*container->source, secondPart);
        if (!secondResult.isSuccess)
        {
            *errorText = secondResult.errorText;
            return false;
        }

        if (!TextHelper::rewrite(work, container, reference.node, firstPart, PDFContentStateLeak(), errorText, TextHelper::withOverride(std::nullopt)))
        {
            return false;
        }

        PDFContentNodeId textId;
        if (!TextHelper::insertTextObject(work, container, parentId, index + 1, state, leak, hasClipEffect, secondResult, &textId, errorText))
        {
            return false;
        }
        work.setAddedNodeAsObject(container, textId);
        return true;
    }

    bool computeConvert(Work& work, QString* errorText)
    {
        if (!checkNodes(m_texts, PDFContentTextCommands::tr("There is no text to convert."), errorText))
        {
            return false;
        }

        for (const PDFContentNodeReference& reference : m_texts)
        {
            if (!convertText(work, reference, errorText))
            {
                return false;
            }
        }
        return true;
    }

    bool convertText(Work& work, const PDFContentNodeReference& reference, QString* errorText)
    {
        Work::Container* container = nullptr;
        PDFContentNodePointer node;
        PDFContentTextModel model;
        if (!TextHelper::getText(work, reference, &container, &node, &model, true, errorText))
        {
            return false;
        }
        setPlace(work.getSession(), reference.container);

        if (model.isClipping())
        {
            *errorText = PDFContentTextCommands::tr("A text, which adds to the clipping path, cannot be converted to paths.");
            return false;
        }

        // R9-1: the own override of the text (a move, a color of the whole text) goes into the paths and their states
        std::optional<PDFContentStateOverride> remainingOverride;
        if (!TextHelper::bakeOverride(work.getSession(), node->getOverride(), &model, nullptr, &remainingOverride, errorText))
        {
            return false;
        }

        PDFContentFontProvider* provider = work.getSession()->getFontProvider();

        // The paths of the glyphs in the object space (the user space of the text)
        struct Glyph
        {
            size_t run = 0;
            size_t item = 0;
            PDFContentPath path;
        };
        std::vector<Glyph> glyphs;
        for (size_t itemIndex = 0; itemIndex < model.getItemCount(); ++itemIndex)
        {
            const PDFContentTextModelItem& item = model.getItems()[itemIndex];
            if (!item.isGlyph())
            {
                continue;
            }

            const PDFContentTextRun& run = model.getRuns()[item.run];
            if (run.textState.renderingMode == TextRenderingMode::Invisible && !run.isType3)
            {
                continue;
            }

            const PDFReal fontSize = run.textState.fontSize;
            const PDFReal scaling = run.textState.horizontalScaling * 0.01;
            const PDFReal rise = run.textState.rise;
            QPainterPath painterPath;
            if (run.isFallback && run.fontObject.isReference() && provider->isFallbackFont(run.fontObject.getReference()))
            {
                const std::optional<PDFContentPath> path = provider->getGlyphPath(run.fontObject.getReference(), item.code);
                if (!path)
                {
                    *errorText = PDFContentTextCommands::tr("A glyph of the text has no outline, so the text cannot be converted to paths.");
                    return false;
                }
                const QTransform matrix = QTransform(0.001 * fontSize * scaling, 0.0, 0.0, 0.001 * fontSize, 0.0, rise) * item.textMatrix;
                Glyph glyph;
                glyph.run = item.run;
                glyph.item = itemIndex;
                glyph.path = path->transformed(matrix);
                if (!glyph.path.isEmpty())
                {
                    glyphs.push_back(std::move(glyph));
                }
                continue;
            }

            if (item.isWithoutFont || (item.hasOutline && !item.outline))
            {
                // A glyph procedure of a Type 3 font of the document, or a glyph no font has
                *errorText = PDFContentTextCommands::tr("A glyph of the text has no outline, so the text cannot be converted to paths.");
                return false;
            }

            if (!item.outline || item.outline->isEmpty())
            {
                continue;
            }

            const PDFReal sign = fontSize < 0.0 ? -1.0 : 1.0;
            painterPath = item.outline->createPath(QTransform(scaling * sign, 0.0, 0.0, sign, 0.0, rise) * item.textMatrix);

            Glyph glyph;
            glyph.run = item.run;
            glyph.item = itemIndex;
            for (int i = 0; i < painterPath.elementCount(); ++i)
            {
                const QPainterPath::Element element = painterPath.elementAt(i);
                switch (element.type)
                {
                    case QPainterPath::MoveToElement:
                        if (!glyph.path.isEmpty())
                        {
                            glyph.path.close();
                        }
                        glyph.path.moveTo(QPointF(element.x, element.y));
                        break;
                    case QPainterPath::LineToElement:
                        glyph.path.lineTo(QPointF(element.x, element.y));
                        break;
                    case QPainterPath::CurveToElement:
                        if (i + 2 < painterPath.elementCount())
                        {
                            const QPainterPath::Element control = painterPath.elementAt(i + 1);
                            const QPainterPath::Element end = painterPath.elementAt(i + 2);
                            glyph.path.curveTo(QPointF(element.x, element.y), QPointF(control.x, control.y), QPointF(end.x, end.y));
                            i += 2;
                        }
                        break;
                    case QPainterPath::CurveToDataElement:
                        break;
                }
            }
            if (!glyph.path.isEmpty())
            {
                glyph.path.close();
                glyphs.push_back(std::move(glyph));
            }
        }

        const PDFContentNodeId parentId = node->getParentId();
        const PDFInteger index = Work::getIndex(container, reference.node);
        const State begin{ node->getState(), node->getSymbolicState() };
        const PDFContentStateLeak leak = node->getLeak();
        const QRectF boundingBox = node->getBoundingBox();
        const QString text = model.getText();

        // A text inside of tagged content: the paths get /Span with /ActualText inside of the
        // sequence (ISO 32000-2, 14.9.4; the structure element is not changed)
        bool isTagged = false;
        for (const PDFContentNodePointer& ancestor : Work::getSourceAncestors(container, reference.node))
        {
            isTagged = isTagged || (ancestor->getKind() == Kind::MarkedContent && ancestor->getData().mcid.has_value());
        }

        work.eraseNode(container, reference.node);

        PDFContentNodeId groupParent = parentId;
        PDFInteger groupIndex = index;
        if (isTagged)
        {
            if (!insertActualTextSpan(work, container, parentId, index, text, begin, boundingBox, &groupParent, errorText))
            {
                return false;
            }
            groupIndex = 0;
        }

        PDFContentNodeId groupId;
        if (!work.insertGroup(container, groupParent, groupIndex, begin, boundingBox, &groupId, errorText))
        {
            return false;
        }
        work.setAddedNodeAsObject(container, isTagged ? groupParent : groupId);

        // The paths with the colors and the line state of their runs (a state run where the run changes), inside of
        // the marked content of the text in its nesting (R9-12: an MCID, a layer, /ActualText stay around the paths of
        // their glyphs; a sequence with an MCID gets /Span << /ActualText >> of its glyphs inside it, 14.9.4)
        const std::vector<PDFContentTextWrap>& wraps = model.getWraps();
        std::vector<PDFContentNodeId> parents = { groupId };            // The open nodes, the innermost last
        std::vector<std::pair<size_t, size_t>> openWraps;               // The open wraps and the count of the nodes each one opened
        std::vector<PDFContentNodeId> markedContents;                   // The marked contents made (their leaks)
        size_t nextWrap = 0;
        size_t nextGlyph = 0;
        State current = begin;

        for (size_t itemIndex = 0; itemIndex <= model.getItemCount(); ++itemIndex)
        {
            while (!openWraps.empty() && wraps[openWraps.back().first].firstItem + wraps[openWraps.back().first].itemCount <= itemIndex)
            {
                parents.resize(parents.size() - openWraps.back().second);
                openWraps.pop_back();
            }

            if (itemIndex == model.getItemCount())
            {
                break;
            }

            while (nextWrap < wraps.size() && wraps[nextWrap].firstItem <= itemIndex)
            {
                const PDFContentTextWrap& wrap = wraps[nextWrap];

                // The box of the paths of its glyphs
                QRectF box;
                for (size_t i = nextGlyph; i < glyphs.size() && glyphs[i].item < wrap.firstItem + wrap.itemCount; ++i)
                {
                    const QRectF glyphBox = model.getMatrix().mapRect(glyphs[i].path.getBoundingBox());
                    box = box.isNull() ? glyphBox : box.united(glyphBox);
                }

                const size_t parentCount = parents.size();
                if (!insertWrap(work, container, model, wrap, current, box, &parents, &markedContents, errorText))
                {
                    return false;
                }

                if (wrap.itemCount == 0)
                {
                    parents.resize(parentCount);
                }
                else
                {
                    openWraps.emplace_back(nextWrap, parents.size() - parentCount);
                }
                ++nextWrap;
            }

            for (; nextGlyph < glyphs.size() && glyphs[nextGlyph].item == itemIndex; ++nextGlyph)
            {
                if (!insertPath(work, container, model, glyphs[nextGlyph].run, glyphs[nextGlyph].path, parents.back(), &current, errorText))
                {
                    return false;
                }
            }
        }

        // The leak of a marked content is the leak of its children (the innermost first)
        for (auto it = markedContents.rbegin(); it != markedContents.rend(); ++it)
        {
            work.refreshLeaks(container, *it);
        }

        // R-3: what the text leaked reaches the nodes behind it
        const PDFInteger residualIndex = Work::getIndex(container, isTagged ? groupParent : groupId) + 1;
        if (!work.insertResidual(container, parentId, residualIndex, begin, leak, errorText))
        {
            return false;
        }
        work.refreshLeaks(container, parentId);
        return true;
    }

    /// The marked content /Span << /ActualText (text) >> BDC ... EMC (ISO 32000-2, 14.9.4) at a place
    static bool insertActualTextSpan(Work& work, Work::Container* container, PDFContentNodeId parentId, PDFInteger index, const QString& text, const State& state,
                                     const QRectF& boundingBox, PDFContentNodeId* id, QString* errorText)
    {
        PDFDictionaryBuilder properties;
        properties.setEntry(PDFInplaceOrMemoryString("ActualText"), PDFObject::createString(TextHelper::toTextString(text)));
        const PDFObject propertiesObject = PDFObject::createDictionary(std::move(properties));
        QByteArray inlineText;
        if (!Helper::writeObject(propertiesObject, 0, &inlineText))
        {
            *errorText = PDFContentTextCommands::tr("The replacement text of the paths cannot be written.");
            return false;
        }

        PDFContentNode::Data span;
        span.kind = Kind::MarkedContent;
        span.id = work.getSession()->allocateNodeId();
        span.tag = "Span";
        span.properties = propertiesObject;
        span.actualText = text;
        span.state = state.resolved;
        span.symbolicState = state.symbolic;
        span.boundingBox = boundingBox;
        span.prefix = PDFContentOperationSpan{ work.appendOperation(container, Helper::createOperation(PDFContentOperator::MarkedContentBeginWithProperties, "/Span " + inlineText + " BDC")), 1 };
        span.suffix = PDFContentOperationSpan{ work.appendOperation(container, Helper::createOperation(PDFContentOperator::MarkedContentEnd, "EMC")), 1 };
        *id = span.id;
        return work.insertNode(container, std::move(span), parentId, index, errorText);
    }

    /// A wrap of the model (marked content inside of the text object) as a MarkedContent node at the end of the
    /// innermost open node, its BDC / BMC copied; a wrap with an MCID and without /ActualText gets a /Span with the
    /// text of its glyphs inside it (R9-12). The new nodes are pushed onto \p parents.
    static bool insertWrap(Work& work,
                           Work::Container* container,
                           const PDFContentTextModel& model,
                           const PDFContentTextWrap& wrap,
                           const State& state,
                           const QRectF& boundingBox,
                           std::vector<PDFContentNodeId>* parents,
                           std::vector<PDFContentNodeId>* markedContents,
                           QString* errorText)
    {
        const PDFContentNodePointer original = container->source->getNode(wrap.node);
        if (!original || original->getPrefix().count == 0)
        {
            *errorText = PDFContentTextCommands::tr("The marked content inside of the text cannot be written.");
            return false;
        }

        PDFContentNode::Data data = original->getData();
        data.kind = Kind::MarkedContent;
        data.id = work.getSession()->allocateNodeId();
        data.parentId = PDFContentNodeId();
        data.override.reset();
        data.leak = PDFContentStateLeak();
        data.isModified = false;
        data.state = state.resolved;
        data.symbolicState = state.symbolic;
        data.boundingBox = boundingBox;

        const PDFContentOperationSpan& span = original->getPrefix();
        size_t first = 0;
        for (size_t i = 0; i < span.count; ++i)
        {
            const size_t operationIndex = work.appendOperation(container, PDFContentOperation::createCopy(container->source->getOperations().getOperation(span.first + i)));
            first = i == 0 ? operationIndex : first;
        }
        data.prefix = PDFContentOperationSpan{ first, span.count };
        data.suffix = PDFContentOperationSpan{ work.appendOperation(container, Helper::createOperation(PDFContentOperator::MarkedContentEnd, "EMC")), 1 };

        const PDFContentNodeId id = data.id;
        if (!work.insertNode(container, std::move(data), parents->back(), -1, errorText))
        {
            return false;
        }
        parents->push_back(id);
        markedContents->push_back(id);

        if (wrap.mcid && !wrap.actualText && wrap.itemCount > 0)
        {
            PDFContentNodeId spanId;
            if (!insertActualTextSpan(work, container, id, -1, model.getText(wrap.firstItem, wrap.itemCount), state, boundingBox, &spanId, errorText))
            {
                return false;
            }
            parents->push_back(spanId);
            markedContents->push_back(spanId);
        }
        return true;
    }

    /// The path of a glyph at the end of a node: a state run in front of it, when its run has another state than
    /// \p current (which it is then)
    static bool insertPath(Work& work, Work::Container* container, const PDFContentTextModel& model, size_t runIndex, const PDFContentPath& glyphPath, PDFContentNodeId parentId, State* current, QString* errorText)
    {
        {
            const PDFContentTextRun& run = model.getRuns()[runIndex];
            const PDFContentNodeId groupId = parentId;
            const State target{ run.state, run.symbolicState };
            PDFContentStatePropertySet difference = PDFContentResolvedState::getDifference(*current->resolved, *target.resolved);

            PDFContentStateOverride override;
            for (const Property property : difference.getProperties())
            {
                if (Helper::isTextProperty(property) || model.getOverriddenProperties().contains(property))
                {
                    continue;
                }

                PDFContentStateValue value;
                bool isSkipped = false;
                if (!Helper::makeValue(property, target, container->source->getOperations(), &value, &isSkipped, errorText))
                {
                    return false;
                }
                if (!isSkipped)
                {
                    override.properties[property] = std::move(value);
                }
            }

            if (!override.isEmpty())
            {
                PDFContentStateLeak runLeak = Helper::makeLeak(*current, target, container->isForm, false);
                if (!work.insertStateRun(container, groupId, -1, *current, std::move(override), std::move(runLeak), errorText))
                {
                    return false;
                }
            }
            *current = target;

            PDFContentNode::Data path;
            path.kind = Kind::Path;
            path.id = work.getSession()->allocateNodeId();
            path.path = glyphPath;
            path.isModified = true;
            path.state = target.resolved;
            path.symbolicState = target.symbolic;
            path.boundingBox = model.getMatrix().mapRect(glyphPath.getBoundingBox());
            switch (run.textState.renderingMode)
            {
                case TextRenderingMode::Stroke:
                    path.paint.stroke = true;
                    break;
                case TextRenderingMode::FillStroke:
                    path.paint.fill = true;
                    path.paint.stroke = true;
                    break;
                default:
                    path.paint.fill = true;
                    break;
            }
            if (run.isType3)
            {
                // A glyph procedure of a fallback font fills (the rendering mode does not apply, 9.3.6)
                path.paint.fill = true;
                path.paint.stroke = false;
            }

            return work.insertNode(container, std::move(path), groupId, -1, errorText);
        }
    }

    static bool registerTypes()
    {
        bool result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_MERGE_TEXTS, &PDFContentTextObjectsCommand::fromJsonMerge);
        result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SPLIT_TEXT, &PDFContentTextObjectsCommand::fromJsonSplit) && result;
        result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_CONVERT_TEXT_TO_PATHS, &PDFContentTextObjectsCommand::fromJsonConvert) && result;
        return result;
    }

    static const bool s_isRegistered;

    Operation m_operation;
    std::vector<PDFContentNodeReference> m_texts;
    size_t m_position = 0;
};

const bool PDFContentTextObjectsCommand::s_isRegistered = PDFContentTextObjectsCommand::registerTypes();

/// SetGlyphUnicode
class PDFContentSetGlyphUnicodeCommand : public PDFContentModelCommand
{
public:
    using TextHelper = PDFContentTextCommandHelper;

    explicit PDFContentSetGlyphUnicodeCommand(PDFContentNodeReference text, size_t item, QString unicode) :
        m_text(text),
        m_item(item),
        m_unicode(std::move(unicode))
    {
        setPlace(nullptr, m_text.container);
    }

    virtual QString getText() const override { return PDFContentTextCommands::tr("Set Glyph Unicode"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_SET_GLYPH_UNICODE; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_text));
        object.insert(QLatin1String(PDFContentTextCommands::KEY_ITEM), qint64(m_item));
        object.insert(QLatin1String(PDFContentTextCommands::KEY_UNICODE), m_unicode);
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentTextCommands::KEY_ITEM, PDFContentTextCommands::KEY_UNICODE }, path, errors);
        PDFContentNodeReference text;
        result = PDFContentCommandJson::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &text) && result;
        size_t item = 0;
        result = TextHelper::readSize(object, PDFContentTextCommands::KEY_ITEM, true, path, errors, &item) && result;
        QString unicode;
        result = TextHelper::readString(object, PDFContentTextCommands::KEY_UNICODE, path, errors, &unicode) && result;
        return result ? PDFContentTextCommands::createSetGlyphUnicode(text, item, unicode) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        QString unicode;
        if (!TextHelper::normalizeText(m_unicode, &unicode, errorText))
        {
            return false;
        }
        if (unicode.isEmpty() || unicode.contains(QChar(u'\n')) || unicode.size() > TextHelper::MAXIMUM_UNICODE_LENGTH)
        {
            *errorText = PDFContentTextCommands::tr("The Unicode value of a glyph must be one to %Ln character(s) without a line break.", nullptr, int(TextHelper::MAXIMUM_UNICODE_LENGTH));
            return false;
        }

        Work::Container* container = nullptr;
        PDFContentNodePointer node;
        PDFContentTextModel model;
        if (!TextHelper::getText(work, m_text, &container, &node, &model, true, errorText))
        {
            return false;
        }
        setPlace(work.getSession(), m_text.container);

        if (m_item >= model.getItemCount() || !model.getItems()[m_item].isGlyph() || model.getItems()[m_item].isWithoutFont)
        {
            *errorText = PDFContentTextCommands::tr("The Unicode value is set to a glyph of a font only.");
            return false;
        }

        const PDFContentTextModelItem& glyph = model.getItems()[m_item];
        const PDFContentTextRun& run = model.getRuns()[glyph.run];
        const PDFFont* font = run.textState.font.data();
        if (glyph.text == unicode)
        {
            *errorText = PDFContentTextCommands::tr("The glyph has this Unicode value already.");
            setRefusedAsUnchanged(true);
            return false;
        }

        // R9-9: a fallback font is one of the provider (a copy of a font of the document made by an earlier change of
        // a Unicode value is a provisional reference too, but a font of the document)
        PDFContentEditSession* session = work.getSession();
        if (!font || (run.fontObject.isReference() && session->getFontProvider()->isFallbackFont(run.fontObject.getReference())))
        {
            *errorText = PDFContentTextCommands::tr("The Unicode value of this glyph cannot be changed.");
            return false;
        }

        // FX10: the font object and its map are read through the session (a replaced object, a new object, else the
        // document) - PDFContentEditSession::getObject
        const PDFDocument* document = session->getDocument();
        auto resolve = [&work](const PDFObject& object) { return work.getObject(object); };

        const PDFObject fontObject = resolve(run.fontObject);
        const PDFObject toUnicodeObject = fontObject.isDictionary() ? fontObject.getDictionary()->get("ToUnicode") : PDFObject();
        if (!document || !fontObject.isDictionary() || (!run.fontObject.isReference() && !toUnicodeObject.isReference()))
        {
            // A direct font dictionary without a map of its own cannot be replaced (the content names no object of it)
            *errorText = PDFContentTextCommands::tr("The Unicode value of this glyph cannot be changed.");
            return false;
        }

        // The new /ToUnicode (ISO 32000-2, 9.10.3)
        QByteArray data;
        auto appendEntry = [&data](const QByteArray& code, const QString& text)
        {
            QByteArray value;
            for (const QChar character : text)
            {
                value.append(char((character.unicode() >> 8) & 0xFF));
                value.append(char(character.unicode() & 0xFF));
            }
            data.append("<" + code.toHex().toUpper() + "> <" + value.toHex().toUpper() + ">\n");
        };

        const bool isType0 = font->getFontType() == FontType::Type0;
        const PDFObject existing = resolve(fontObject.getDictionary()->get("ToUnicode"));
        if (existing.isStream())
        {
            // A font with a map (R9-10, R9-18): the mapping of the code replaced, every other one kept
            if (!TextHelper::replaceUnicodeEntry(document->getDecodedStream(existing.getStream()), glyph.codeBytes, unicode, &data))
            {
                *errorText = PDFContentTextCommands::tr("The Unicode map of the font cannot be read.");
                return false;
            }
        }
        else if (!isType0)
        {
            // A simple font: the complete map of every code with a Unicode value
            data.append("/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n");
            data.append("/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<00> <FF>\nendcodespacerange\n");
            std::vector<std::pair<QByteArray, QString>> entries;
            for (unsigned int code = 0; code <= 255; ++code)
            {
                PDFContentTextLayout::Code layoutCode;
                layoutCode.bytes = QByteArray(1, char(code));
                layoutCode.code = code;
                layoutCode.cid = code;
                const QString text = code == glyph.code ? unicode : PDFContentTextLayout::getUnicode(font, layoutCode);
                if (!text.isEmpty())
                {
                    entries.emplace_back(layoutCode.bytes, text);
                }
            }
            for (size_t first = 0; first < entries.size(); first += 100)
            {
                const size_t count = std::min<size_t>(100, entries.size() - first);
                data.append(QByteArray::number(qulonglong(count)) + " beginbfchar\n");
                for (size_t i = first; i < first + count; ++i)
                {
                    appendEntry(entries[i].first, entries[i].second);
                }
                data.append("endbfchar\n");
            }
            data.append("endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n");
        }
        else
        {
            // A Type 0 font without a map: a map of this code
            data.append("/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n");
            data.append("/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n");
            data.append("<" + QByteArray(glyph.codeBytes.size(), '\0').toHex().toUpper() + "> <" + QByteArray(glyph.codeBytes.size(), '\xFF').toHex().toUpper() + ">\nendcodespacerange\n1 beginbfchar\n");
            appendEntry(glyph.codeBytes, unicode);
            data.append("endbfchar\nendcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n");
        }

        PDFDictionaryBuilder streamDictionary;
        streamDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));
        const PDFObject toUnicode = PDFObject::createStream(PDFStream(streamDictionary, QByteArray(data)));

        // FX10 (the value is a property of the font): the object, which holds the map, is replaced
        // for the whole document - the /ToUnicode stream, when the font names one by a reference (every font
        // dictionary sharing the stream follows: the value belongs to the map), else the font dictionary gets the key
        // (a new stream). The text object is not rewritten: the session decodes every loaded show of the font again.
        if (toUnicodeObject.isReference() && existing.isStream())
        {
            return work.replaceObject(toUnicodeObject.getReference(), toUnicode, errorText);
        }

        if (!run.fontObject.isReference())
        {
            *errorText = PDFContentTextCommands::tr("The Unicode value of this glyph cannot be changed.");
            return false;
        }

        const PDFObjectReference toUnicodeReference = work.getSession()->addNewObject(toUnicode);
        PDFDictionaryBuilder fontDictionary(*fontObject.getDictionary());
        fontDictionary.setEntry(PDFInplaceOrMemoryString("ToUnicode"), PDFObject::createReference(toUnicodeReference));
        return work.replaceObject(run.fontObject.getReference(), PDFObject::createDictionary(std::move(fontDictionary)), errorText);
    }

private:
    static const bool s_isRegistered;

    PDFContentNodeReference m_text;
    size_t m_item = 0;
    QString m_unicode;
};

const bool PDFContentSetGlyphUnicodeCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_GLYPH_UNICODE, &PDFContentSetGlyphUnicodeCommand::fromJson);

/// R9-8 (R-1, from E2): a text, which adds to the clipping path, is moved and restyled by
/// a canonical rewrite in place - the engine calls these functions (PDFContentCommandWork::s_clippingTextTransform,
/// s_clippingTextProperties) for such a text instead of a wrap. Private to this file.
class PDFContentTextClippingHooks
{
public:
    PDFContentTextClippingHooks() = delete;

    using Work = PDFContentCommandWork;
    using TextHelper = PDFContentTextCommandHelper;
    using Property = PDFContentStateProperty;

    /// The model of the text as the container had it before the command; the text must be unchanged by the command
    /// so far (the model is read from the version before it) and editable in place
    static bool getModel(Work::Container* container, PDFContentNodeId id, PDFContentTextModel* model, const QString& refusal, QString* errorText)
    {
        const PDFContentNodePointer node = container->editor->getNode(id);
        const PDFContentNodePointer original = container->source->getNode(id);
        bool isUnchanged = node && original && node->getPrefix().first == original->getPrefix().first && node->getPrefix().count == original->getPrefix().count &&
                           node->getSuffix().first == original->getSuffix().first && node->getSuffix().count == original->getSuffix().count &&
                           node->getChildren().size() == original->getChildren().size() && !node->getOverride();
        for (size_t i = 0; isUnchanged && i < node->getChildren().size(); ++i)
        {
            isUnchanged = node->getChildren()[i]->getId() == original->getChildren()[i]->getId();
        }

        if (isUnchanged)
        {
            *model = PDFContentTextModel::create(*container->source, id);
        }
        if (!isUnchanged || !model->isEditable())
        {
            *errorText = refusal;
            return false;
        }
        return true;
    }

    static bool transform(Work& work, Work::Container* container, PDFContentNodeId id, const QTransform& displacement, QString* errorText)
    {
        PDFContentTextModel model;
        if (!getModel(container, id, &model, PDFTranslationContext::tr("A text, which adds to the clipping path, cannot be moved yet."), errorText))
        {
            return false;
        }

        // A pattern and a soft mask stay where they are, while the glyphs move (R-5, R-6 need a wrap)
        for (const PDFContentTextRun& run : model.getRuns())
        {
            const PDFContentCommandState state{ run.state, run.symbolicState };
            if (!state.isValid() || PDFContentCommandHelper::isPatternColor(state, false) || PDFContentCommandHelper::isPatternColor(state, true) || run.state->hasSoftMask())
            {
                *errorText = PDFContentTextCommands::tr("A text, which adds to the clipping path and is painted with a pattern or a soft mask, cannot be moved yet.");
                return false;
            }
        }

        // The move D of the default space in the object space: M x D x M^-1 (M = the matrix of the model)
        QTransform inverse;
        if (!PDFContentCommandHelper::invertMatrix(model.getMatrix(), &inverse))
        {
            *errorText = PDFTranslationContext::tr("The object cannot be moved, because its transformation matrix cannot be inverted.");
            return false;
        }

        const PDFContentTextModel moved = model.transformed(model.getMatrix() * displacement * inverse);
        return TextHelper::rewrite(work, container, id, moved, std::nullopt, errorText);
    }

    static bool setProperties(Work& work,
                              Work::Container* container,
                              PDFContentNodeId id,
                              const std::map<Property, PDFContentStateValue>& properties,
                              const PDFContentPaintSwitches& switches,
                              QString* errorText)
    {
        PDFContentTextModel model;
        if (!getModel(container, id, &model, PDFTranslationContext::tr("A text, which adds to the clipping path, cannot be restyled yet."), errorText))
        {
            return false;
        }

        PDFContentTextModel changed = model;
        if (!TextHelper::bakeRuns(work.getSession(), &changed, properties, errorText))
        {
            return false;
        }

        // The switches of the painting change the painting part of the mode of every run, the clip stays (ISO
        // 32000-2, 9.3.6, Table 104); the mode does not apply to a Type 3 font
        std::vector<PDFContentTextRun> runs = changed.getRuns();
        bool isChanged = false;
        for (size_t i = 0; i < runs.size(); ++i)
        {
            PDFContentTextRun& run = runs[i];
            if (!switches.isEmpty() && !run.isType3)
            {
                const int mode = int(run.textState.renderingMode);
                const int clip = mode >= 4 ? 4 : 0;
                const int paint = mode - clip;
                const bool isFilled = switches.fill.value_or(paint == 0 || paint == 2);
                const bool isStroked = switches.stroke.value_or(paint == 1 || paint == 2);
                const TextRenderingMode switched = TextRenderingMode(clip + (isFilled ? (isStroked ? 2 : 0) : (isStroked ? 1 : 3)));
                if (switched != run.textState.renderingMode)
                {
                    run.textState.renderingMode = switched;
                    run.state = TextHelper::createState(*run.state, [switched](PDFPageContentProcessorState& state) { state.setTextRenderingMode(switched); });
                }
            }

            // A value the run has already is no change (the values compared as the engine compares them)
            const PDFContentTextRun& original = model.getRuns()[i];
            isChanged = isChanged || run.textState.renderingMode != original.textState.renderingMode;
            for (const auto& item : properties)
            {
                PDFContentStateValue current;
                bool isSkipped = false;
                QString ignoredText;
                const PDFContentCommandState state{ original.state, original.symbolicState };
                if (!PDFContentCommandHelper::makeValue(item.first, state, container->source->getOperations(), &current, &isSkipped, &ignoredText) || isSkipped ||
                    !PDFContentStateValue::isEqual(current, item.second))
                {
                    isChanged = true;
                }
            }
        }

        // Every glyph has the values already: nothing is written (the engine counts the text as set)
        if (!isChanged)
        {
            return true;
        }

        changed = changed.withRunsOnly(std::move(runs));
        return TextHelper::rewrite(work, container, id, changed, std::nullopt, errorText);
    }

private:
    static bool registerHooks()
    {
        Work::s_clippingTextTransform = &PDFContentTextClippingHooks::transform;
        Work::s_clippingTextProperties = &PDFContentTextClippingHooks::setProperties;
        return true;
    }

    static const bool s_isRegistered;
};

const bool PDFContentTextClippingHooks::s_isRegistered = PDFContentTextClippingHooks::registerHooks();

bool PDFContentTextProperties::isEmpty() const
{
    return !fontSize && !characterSpacing && !wordSpacing && !horizontalScaling && !rise && !leading && !renderingMode && !fillColor && !strokeColor && !font && !wrap;
}

PDFContentCommandPointer PDFContentTextCommands::createReplaceText(PDFContentNodeReference text, size_t first, size_t count, QString newText, std::optional<PDFContentTextWrapOptions> wrap, bool isLineStart)
{
    return std::make_shared<PDFContentReplaceTextCommand>(text, first, count, std::move(newText), wrap, false, isLineStart);
}

PDFContentCommandPointer PDFContentTextCommands::createReplaceText(PDFContentNodeReference text, size_t first, size_t count, QString newText, std::optional<PDFContentTextWrapOptions> wrap)
{
    return std::make_shared<PDFContentReplaceTextCommand>(text, first, count, std::move(newText), wrap, false);
}

PDFContentCommandPointer PDFContentTextCommands::createSetText(PDFContentNodeReference text, QString newText, std::optional<PDFContentTextWrapOptions> wrap)
{
    return std::make_shared<PDFContentReplaceTextCommand>(text, 0, 0, std::move(newText), wrap, true);
}

PDFContentCommandPointer PDFContentTextCommands::createJoinLines(PDFContentNodeReference text, size_t position, std::optional<PDFContentTextWrapOptions> wrap)
{
    return std::make_shared<PDFContentJoinLinesCommand>(text, position, wrap);
}

PDFContentCommandPointer PDFContentTextCommands::createSetTextProperties(PDFContentNodeReference text, size_t first, size_t count, PDFContentTextProperties properties)
{
    return std::make_shared<PDFContentSetTextPropertiesCommand>(text, first, count, std::move(properties));
}

PDFContentCommandPointer PDFContentTextCommands::createAddText(PDFContentNodeReference parent, PDFInteger index, QPointF origin, QString newText, PDFContentNewTextOptions options)
{
    return std::make_shared<PDFContentAddTextCommand>(parent, index, origin, std::move(newText), std::move(options));
}

PDFContentCommandPointer PDFContentTextCommands::createMergeTexts(std::vector<PDFContentNodeReference> texts)
{
    return std::make_shared<PDFContentTextObjectsCommand>(PDFContentTextObjectsCommand::Operation::Merge, std::move(texts), 0);
}

PDFContentCommandPointer PDFContentTextCommands::createSplitText(PDFContentNodeReference text, size_t position)
{
    return std::make_shared<PDFContentTextObjectsCommand>(PDFContentTextObjectsCommand::Operation::Split, std::vector<PDFContentNodeReference>{ text }, position);
}

PDFContentCommandPointer PDFContentTextCommands::createConvertTextToPaths(std::vector<PDFContentNodeReference> texts)
{
    return std::make_shared<PDFContentTextObjectsCommand>(PDFContentTextObjectsCommand::Operation::ConvertToPaths, std::move(texts), 0);
}

PDFContentCommandPointer PDFContentTextCommands::createSetGlyphUnicode(PDFContentNodeReference text, size_t item, QString unicode)
{
    return std::make_shared<PDFContentSetGlyphUnicodeCommand>(text, item, std::move(unicode));
}

PDFContentTextModel PDFContentTextCommands::getModel(const PDFContentEditSession* session, const PDFContentNodeReference& text)
{
    if (!session)
    {
        return PDFContentTextModel();
    }

    const PDFContentContainerPointer container = session->getContainer(text.container);
    return container ? PDFContentTextModel::create(*container, text.node) : PDFContentTextModel();
}

std::vector<PDFContentTextEncoding> PDFContentTextCommands::classifyText(PDFContentEditSession* session, const PDFContentNodeReference& text, size_t position, const QString& newText)
{
    const PDFContentTextModel model = getModel(session, text);
    return model.classifyText(newText, position, session ? session->getFontProvider() : nullptr);
}

// ---------------------------------------------------------------------------------------------
//  FX9 (stage E2, review R11-9): every match of Replace All in one text object by one command
// ---------------------------------------------------------------------------------------------

/// EditText: replace_text_parts - the ranges of one text replaced at once (the model built once, the ranges from the
/// last one to the first one, so the positions of each are those of the text before the command)
class PDFContentReplaceTextPartsCommand : public PDFContentModelCommand
{
public:
    using TextHelper = PDFContentTextCommandHelper;
    using Part = std::tuple<size_t, size_t, QString>;

    static constexpr const char* TYPE = "replace_text_parts";
    static constexpr const char* KEY_PARTS = "parts";

    explicit PDFContentReplaceTextPartsCommand(PDFContentNodeReference text, std::vector<Part> parts) :
        m_text(text),
        m_parts(std::move(parts))
    {
        setPlace(nullptr, m_text.container);
    }

    virtual QString getText() const override { return PDFContentTextCommands::tr("Replace Text"); }
    virtual QByteArray getType() const override { return QByteArray(TYPE); }

    virtual QJsonObject toJson() const override
    {
        QJsonArray parts;
        for (const Part& part : m_parts)
        {
            QJsonObject item;
            item.insert(QLatin1String(PDFContentTextCommands::KEY_FIRST), qint64(std::get<0>(part)));
            item.insert(QLatin1String(PDFContentTextCommands::KEY_COUNT), qint64(std::get<1>(part)));
            item.insert(QLatin1String(PDFContentTextCommands::KEY_TEXT), std::get<2>(part));
            parts.append(item);
        }

        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(TYPE));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_text));
        object.insert(QLatin1String(KEY_PARTS), parts);
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, KEY_PARTS }, path, errors);

        PDFContentNodeReference text;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &text) && result;

        // The count of the parts is checked before anything is read of them (at most MAXIMUM_TEXT_LENGTH)
        const QJsonValue value = object.value(QLatin1String(KEY_PARTS));
        const QJsonArray array = value.toArray();
        if (!value.isArray() || array.isEmpty() || array.size() > PDFContentTextModel::MAXIMUM_TEXT_LENGTH)
        {
            Json::addError(errors, path, KEY_PARTS, PDFContentTextCommands::tr("An array of 1 to %Ln part(s) { \"first\", \"count\", \"text\" } is expected.", nullptr, int(PDFContentTextModel::MAXIMUM_TEXT_LENGTH)));
            return nullptr;
        }

        std::vector<Part> parts;
        parts.reserve(size_t(array.size()));
        for (qsizetype i = 0; i < array.size(); ++i)
        {
            const QString itemPath = QStringLiteral("%1.%2[%3]").arg(path, QLatin1String(KEY_PARTS)).arg(i);
            const QJsonObject item = array.at(i).toObject();
            if (!array.at(i).isObject())
            {
                Json::addError(errors, path, KEY_PARTS, PDFContentTextCommands::tr("An array of 1 to %Ln part(s) { \"first\", \"count\", \"text\" } is expected.", nullptr, int(PDFContentTextModel::MAXIMUM_TEXT_LENGTH)));
                return nullptr;
            }

            size_t first = 0;
            size_t count = 0;
            QString newText;
            bool isItemValid = Json::checkKeys(item, { PDFContentTextCommands::KEY_FIRST, PDFContentTextCommands::KEY_COUNT, PDFContentTextCommands::KEY_TEXT }, itemPath, errors);
            isItemValid = TextHelper::readSize(item, PDFContentTextCommands::KEY_FIRST, true, itemPath, errors, &first) && isItemValid;
            isItemValid = TextHelper::readSize(item, PDFContentTextCommands::KEY_COUNT, true, itemPath, errors, &count) && isItemValid;
            isItemValid = TextHelper::readString(item, PDFContentTextCommands::KEY_TEXT, itemPath, errors, &newText) && isItemValid;
            if (!isItemValid)
            {
                return nullptr;
            }
            parts.emplace_back(first, count, std::move(newText));
        }

        return result ? PDFContentTextCommands::createReplaceTextParts(text, std::move(parts)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (m_parts.empty() || m_parts.size() > size_t(PDFContentTextModel::MAXIMUM_TEXT_LENGTH))
        {
            *errorText = PDFContentTextCommands::tr("There is nothing to change.");
            setRefusedAsUnchanged(m_parts.empty());
            return false;
        }

        Work::Container* container = nullptr;
        PDFContentNodePointer node;
        PDFContentTextModel model;
        if (!TextHelper::getText(work, m_text, &container, &node, &model, true, errorText))
        {
            return false;
        }
        setPlace(work.getSession(), m_text.container);

        // A.9 / R12-1: all ranges in one pass of the model (PDFContentTextModel::replacedRanges), ordered by
        // the position (an insertion in front of a range at the same position); each one ends at or in front
        // of the start of the one behind it
        std::vector<TextHelper::TypedText> texts;
        texts.reserve(m_parts.size());
        for (const Part& part : m_parts)
        {
            QString text;
            if (!TextHelper::normalizeText(std::get<2>(part), &text, errorText))
            {
                return false;
            }
            texts.push_back(TextHelper::TypedText{ std::get<0>(part), std::get<1>(part), std::move(text), false });
        }
        std::stable_sort(texts.begin(), texts.end(), [](const TextHelper::TypedText& left, const TextHelper::TypedText& right)
        {
            return std::make_pair(left.first, left.count) < std::make_pair(right.first, right.count);
        });

        std::vector<std::pair<size_t, size_t>> ranges;
        ranges.reserve(texts.size());
        size_t limit = 0;
        for (const TextHelper::TypedText& typed : texts)
        {
            if (typed.first < limit || typed.first > model.getItemCount() || typed.count > model.getItemCount() - typed.first || (typed.count == 0 && typed.text.isEmpty()))
            {
                *errorText = PDFContentTextCommands::tr("The range is not inside of the text.");
                return false;
            }
            limit = typed.first + typed.count;
            ranges.emplace_back(typed.first, typed.count);
        }

        PDFContentTextModel changed = model;
        std::vector<size_t> ends;
        if (!TextHelper::typeTexts(work.getSession(), &changed, texts, &ends, errorText))
        {
            return false;
        }
        changed = TextHelper::updateActualTexts(work.getSession(), *container->source, model, changed, ranges);

        return TextHelper::rewrite(work, container, m_text.node, changed, std::nullopt, errorText);
    }

private:
    static const bool s_isRegistered;

    PDFContentNodeReference m_text;
    std::vector<Part> m_parts;
};

const bool PDFContentReplaceTextPartsCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentReplaceTextPartsCommand::TYPE, &PDFContentReplaceTextPartsCommand::fromJson);

PDFContentCommandPointer PDFContentTextCommands::createReplaceTextParts(PDFContentNodeReference text, std::vector<std::tuple<size_t, size_t, QString>> parts)
{
    return std::make_shared<PDFContentReplaceTextPartsCommand>(text, std::move(parts));
}

bool PDFContentTextCommands::rewriteRunColors(PDFContentCommandWork& work,
                                              const PDFContentNodeReference& text,
                                              bool isFill,
                                              bool isStroke,
                                              const RunColorFunction& colorOf,
                                              bool* isChanged,
                                              QString* errorText)
{
    using TextHelper = PDFContentTextCommandHelper;
    using Work = PDFContentCommandWork;
    using Property = PDFContentStateProperty;

    *isChanged = false;
    Work::Container* container = nullptr;
    PDFContentNodePointer node;
    PDFContentTextModel model;
    if (!TextHelper::getText(work, text, &container, &node, &model, true, errorText))
    {
        return false;
    }

    // The colors asked for leave the own override of the text (R9-2, as SetTextProperties): every run gets them first
    PDFContentStatePropertySet keys;
    if (isFill)
    {
        keys.insert(Property::FillColor);
    }
    if (isStroke)
    {
        keys.insert(Property::StrokeColor);
    }

    std::optional<PDFContentStateOverride> override;
    if (!TextHelper::bakeOverride(work.getSession(), node->getOverride(), &model, &keys, &override, errorText))
    {
        return false;
    }

    std::vector<PDFContentTextRun> runs = model.getRuns();
    for (PDFContentTextRun& run : runs)
    {
        if (!run.state || !run.symbolicState)
        {
            continue;
        }

        for (const bool isStroking : { false, true })
        {
            if ((isStroking && !isStroke) || (!isStroking && !isFill))
            {
                continue;
            }

            std::optional<RunColor> color;
            if (!colorOf(run, isStroking, &color, errorText))
            {
                return false;
            }
            if (!color || !color->space)
            {
                continue;
            }

            PDFColor original;
            for (const PDFReal component : color->value.components)
            {
                original.push_back(PDFColorComponent(component));
            }

            const PDFColorSpacePointer space = color->space;
            const QColor displayColor = color->displayColor;
            run.state = TextHelper::createState(*run.state, [isStroking, &space, &displayColor, &original](PDFPageContentProcessorState& state)
            {
                if (isStroking)
                {
                    state.setStrokeColorSpace(space);
                    state.setStrokeColor(displayColor, original);
                }
                else
                {
                    state.setFillColorSpace(space);
                    state.setFillColor(displayColor, original);
                }
            });

            // The source of the color, as an operator of the content sets it: the writer writes "g", "rg", "k" for a
            // device space and "/name cs ... scn" for a space of the resources (PDFContentCommandHelper::makeValue)
            PDFContentPropertySource source;
            source.origin = PDFContentPropertySource::Origin::Operator;
            source.object = !color->value.deviceSpace.isEmpty() ? PDFObject::createName(color->value.deviceSpace) : color->value.colorSpaceObject;
            run.symbolicState = std::make_shared<const PDFContentSymbolicState>(run.symbolicState->withSource(isStroking ? Property::StrokeColor : Property::FillColor, source));
            *isChanged = true;
        }
    }

    if (!*isChanged)
    {
        return true;
    }

    return TextHelper::rewrite(work, container, text.node, model.withRunsOnly(std::move(runs)), std::nullopt, errorText, TextHelper::withOverride(override));
}

}   // namespace pdf
