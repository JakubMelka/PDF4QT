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

#include "pdfcontentsearch.h"

#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontenttext.h"
#include "pdfoperationcontrol.h"

#include <QLineF>
#include <QTransform>

#include <algorithm>
#include <limits>
#include <map>
#include <tuple>

namespace pdf
{

/// The work of one search: the searched text built from the text objects and the matching
class PDFContentTextSearchHelper
{
public:
    /// A code unit of the searched text and the characters of the text of its object it stands for
    struct Unit
    {
        int source = -1;            ///< Index of the text object (sources), -1 = the space between two objects
        qsizetype rawStart = 0;     ///< The code units of the text of the object [rawStart, rawEnd)
        qsizetype rawEnd = 0;
    };

    /// A text object of the search
    struct Source
    {
        PDFContentNodeId id;
        PDFContentTextModel model;
        QString text;               ///< PDFContentTextModel::getText
        std::vector<size_t> items;  ///< PDFContentTextModel::getTextItems
    };

    explicit PDFContentTextSearchHelper(bool isCaseSensitive) : m_isCaseSensitive(isCaseSensitive) { }

    /// The text of a query as the searched text has it: white space runs as one space, folded without Match case
    static QString normalizeQuery(const QString& query, bool isCaseSensitive)
    {
        PDFContentTextSearchHelper helper(isCaseSensitive);
        helper.appendText(-1, query);
        return helper.m_folded;
    }

    /// Adds the text objects (in their order); the work is the size of their models
    void build(const PDFContentContainer& container, const std::vector<PDFContentNodeId>& textObjects, const PDFOperationControl* control)
    {
        for (const PDFContentNodeId& id : textObjects)
        {
            if (control && control->isOperationCanceled())
            {
                return;
            }

            const PDFContentNodePointer node = container.getNode(id);
            if (!node || node->getKind() != PDFContentNodeKind::TextObject)
            {
                continue;
            }

            Source source;
            source.id = id;
            source.model = PDFContentTextModel::create(container, id);
            if (!source.model.isValid())
            {
                continue;
            }
            source.text = source.model.getText();
            source.items = source.model.getTextItems();
            if (source.text.isEmpty() || qsizetype(source.items.size()) != source.text.size())
            {
                continue;
            }

            // The space between two objects, unless the second one goes on where the first one ended
            if (!m_sources.empty() && !isJoined(m_sources.back(), source))
            {
                appendSpace(-1, 0, 0);
            }

            m_sources.push_back(std::move(source));
            appendText(int(m_sources.size() - 1), m_sources.back().text);
        }
    }

    /// The matches of the normalized query (non-empty, no longer than MAXIMUM_QUERY_LENGTH)
    std::vector<PDFContentTextSearchMatch> find(const QString& query, bool isWholeWords, size_t maximumMatches, const PDFOperationControl* control, bool* isTruncated) const
    {
        std::vector<PDFContentTextSearchMatch> matches;
        qsizetype from = 0;
        while (from <= m_folded.size())
        {
            if (control && control->isOperationCanceled())
            {
                break;
            }

            const qsizetype position = m_folded.indexOf(query, from, Qt::CaseSensitive);
            if (position < 0)
            {
                break;
            }
            const qsizetype end = position + query.size();

            PDFContentTextSearchMatch match;
            if ((isWholeWords && (!isWordBoundaryBefore(position) || !isWordBoundaryAfter(end))) || !createMatch(position, end, &match))
            {
                from = position + 1;
                continue;
            }

            if (matches.size() >= maximumMatches)
            {
                if (isTruncated)
                {
                    *isTruncated = true;
                }
                break;
            }
            matches.push_back(std::move(match));
            from = end;
        }
        return matches;
    }

private:
    static bool isSpace(char32_t codePoint) { return QChar::isSpace(codePoint); }

    /// The code point at a position of a text (a surrogate pair is one), \p unitCount its code units
    static char32_t getCodePoint(const QString& text, qsizetype index, qsizetype* unitCount)
    {
        const QChar character = text.at(index);
        if (character.isHighSurrogate() && index + 1 < text.size() && text.at(index + 1).isLowSurrogate())
        {
            *unitCount = 2;
            return QChar::surrogateToUcs4(character, text.at(index + 1));
        }
        *unitCount = 1;
        return character.unicode();
    }

    void appendSpace(int source, qsizetype rawStart, qsizetype rawEnd)
    {
        if (!m_units.empty() && m_text.endsWith(QLatin1Char(' ')))
        {
            // A run of white space is one space: of the object it began in (a space between objects takes the leading
            // white space of the next object)
            Unit& last = m_units.back();
            if (last.source == source)
            {
                last.rawEnd = rawEnd;
            }
            else if (last.source < 0)
            {
                last = Unit{ source, rawStart, rawEnd };
            }
            return;
        }

        m_text.append(QLatin1Char(' '));
        m_folded.append(QLatin1Char(' '));
        m_units.push_back(Unit{ source, rawStart, rawEnd });
    }

    /// Appends the text of a source (one pass over its code units)
    void appendText(int source, const QString& text)
    {
        for (qsizetype i = 0; i < text.size();)
        {
            qsizetype unitCount = 1;
            const char32_t codePoint = getCodePoint(text, i, &unitCount);
            if (isSpace(codePoint))
            {
                appendSpace(source, i, i + unitCount);
                i += unitCount;
                continue;
            }

            const QString original = text.mid(i, unitCount);
            QString folded = original;
            if (!m_isCaseSensitive)
            {
                // Simple case folding of one code point; a folding, which changes the number of the code units, is not used
                const char32_t foldedCodePoint = QChar::toCaseFolded(codePoint);
                const QString foldedText = QString::fromUcs4(&foldedCodePoint, 1);
                if (foldedText.size() == unitCount)
                {
                    folded = foldedText;
                }
            }

            m_text.append(original);
            m_folded.append(folded);
            for (qsizetype unit = 0; unit < unitCount; ++unit)
            {
                m_units.push_back(Unit{ source, i, i + unitCount });
            }
            i += unitCount;
        }
    }

    /// The second text object goes on where the first one ended: the origin of its first item within a quarter of the
    /// height of the caret at the end of the first one from the end of its last item (both in the default space)
    static bool isJoined(const Source& first, const Source& second)
    {
        const std::vector<PDFContentTextModelItem>& firstItems = first.model.getItems();
        const std::vector<PDFContentTextModelItem>& secondItems = second.model.getItems();
        if (firstItems.empty() || secondItems.empty())
        {
            return false;
        }

        const PDFContentTextModelItem& last = firstItems.back();
        const QPointF end = first.model.getMatrix().map(last.textMatrix.map(QPointF(last.advance, 0.0)));
        const QPointF start = second.model.getMatrix().map(secondItems.front().textMatrix.map(QPointF(0.0, 0.0)));
        const QLineF caret = first.model.getCaretLine(firstItems.size());
        const qreal height = QLineF(first.model.getMatrix().map(caret.p1()), first.model.getMatrix().map(caret.p2())).length();
        return height > 0.0 && QLineF(end, start).length() <= 0.25 * height;
    }

    bool isWordAt(qsizetype index, bool isBefore) const
    {
        if (index < 0 || index >= m_folded.size())
        {
            return false;
        }

        // The code point, which ends at the position (before) or begins at it (after)
        qsizetype start = index;
        if (isBefore && m_folded.at(index).isLowSurrogate() && index > 0 && m_folded.at(index - 1).isHighSurrogate())
        {
            start = index - 1;
        }
        qsizetype unitCount = 1;
        return PDFContentTextSearch::isWordCharacter(getCodePoint(m_folded, start, &unitCount));
    }

    bool isWordBoundaryBefore(qsizetype position) const { return !isWordAt(position - 1, true) || !isWordAt(position, false); }
    bool isWordBoundaryAfter(qsizetype end) const { return !isWordAt(end, false) || !isWordAt(end - 1, true); }

    /// The match of the units [position, end): its parts per object; false, when it covers no character of an object
    bool createMatch(qsizetype position, qsizetype end, PDFContentTextSearchMatch* match) const
    {
        std::vector<std::pair<int, std::pair<qsizetype, qsizetype>>> ranges;
        for (qsizetype index = position; index < end; ++index)
        {
            const Unit& unit = m_units[size_t(index)];
            if (unit.source < 0)
            {
                continue;
            }
            if (ranges.empty() || ranges.back().first != unit.source)
            {
                ranges.emplace_back(unit.source, std::make_pair(unit.rawStart, unit.rawEnd));
            }
            else
            {
                ranges.back().second.first = std::min(ranges.back().second.first, unit.rawStart);
                ranges.back().second.second = std::max(ranges.back().second.second, unit.rawEnd);
            }
        }

        match->text = m_text.mid(position, end - position);
        for (const auto& range : ranges)
        {
            const Source& source = m_sources[size_t(range.first)];
            PDFContentTextSearchPart part;
            part.textObject = source.id;
            part.textStart = range.second.first;
            part.textLength = range.second.second - range.second.first;
            part.text = source.text.mid(part.textStart, part.textLength);
            if (!getItemRange(source.text, source.items, part.textStart, part.textLength, &part.firstItem, &part.itemCount))
            {
                continue;
            }

            const std::vector<PDFContentTextModelItem>& items = source.model.getItems();
            for (size_t item = part.firstItem; item < part.firstItem + part.itemCount && item < items.size(); ++item)
            {
                // A glyph of white space has no highlight (a run of them is one space of the match)
                if (!items[item].isGlyph() || (!items[item].text.isEmpty() && items[item].text.trimmed().isEmpty()))
                {
                    continue;
                }
                const QPolygonF quad = source.model.getMatrix().map(source.model.getItemQuad(item));
                if (!quad.isEmpty())
                {
                    match->boundingRect |= quad.boundingRect();
                    part.quads.push_back(quad);
                }
            }
            match->parts.push_back(std::move(part));
        }
        return !match->parts.empty();
    }

public:
    /// The items of the characters [start, start + length) of a text of a model (a line break stands for no item):
    /// from the first to the last one
    static bool getItemRange(const QString& text, const std::vector<size_t>& items, qsizetype start, qsizetype length, size_t* firstItem, size_t* itemCount)
    {
        size_t first = std::numeric_limits<size_t>::max();
        size_t last = 0;
        for (qsizetype index = std::max(qsizetype(0), start); index < start + length && index < text.size() && size_t(index) < items.size(); ++index)
        {
            if (text.at(index) == QLatin1Char('\n'))
            {
                continue;
            }
            first = std::min(first, items[size_t(index)]);
            last = std::max(last, items[size_t(index)]);
        }
        if (first == std::numeric_limits<size_t>::max())
        {
            return false;
        }
        *firstItem = first;
        *itemCount = last - first + 1;
        return true;
    }

private:
    bool m_isCaseSensitive = false;
    std::vector<Source> m_sources;
    QString m_text;             ///< The searched text as it is
    QString m_folded;           ///< The searched text, folded without Match case (the same length)
    std::vector<Unit> m_units;  ///< One per code unit of m_text
};

std::vector<PDFContentNodeId> PDFContentTextSearch::getTextObjects(const PDFContentContainer& container)
{
    std::vector<PDFContentNodeId> result;
    if (!container.getRoot())
    {
        return result;
    }

    // Iterative, each node once (a tree), not deeper than the builder goes
    std::vector<std::pair<const PDFContentNode*, int>> stack;
    stack.emplace_back(container.getRoot().get(), 0);
    while (!stack.empty())
    {
        const PDFContentNode* node = stack.back().first;
        const int depth = stack.back().second;
        stack.pop_back();

        if (node->getKind() == PDFContentNodeKind::TextObject)
        {
            result.push_back(node->getId());
            continue;
        }
        if (depth >= PDFContentContainer::MAXIMUM_DEPTH + 2)
        {
            continue;
        }

        const std::vector<PDFContentNodePointer>& children = node->getChildren();
        for (auto it = children.rbegin(); it != children.rend(); ++it)
        {
            stack.emplace_back(it->get(), depth + 1);
        }
    }
    return result;
}

std::vector<PDFContentTextSearchMatch> PDFContentTextSearch::find(const PDFContentContainer& container,
                                                                  const std::vector<PDFContentNodeId>& textObjects,
                                                                  const QString& query,
                                                                  const PDFContentTextSearchOptions& options,
                                                                  size_t maximumMatches,
                                                                  const PDFOperationControl* control,
                                                                  bool* isTruncated)
{
    if (isTruncated)
    {
        *isTruncated = false;
    }

    if (query.size() > MAXIMUM_QUERY_LENGTH || query.trimmed().isEmpty())
    {
        return { };
    }

    const QString normalizedQuery = PDFContentTextSearchHelper::normalizeQuery(query, options.isCaseSensitive);
    PDFContentTextSearchHelper helper(options.isCaseSensitive);
    helper.build(container, textObjects, control);
    return helper.find(normalizedQuery, options.isWholeWords, maximumMatches > 0 ? maximumMatches : MAXIMUM_MATCHES, control, isTruncated);
}

std::vector<PDFContentTextSearchMatch> PDFContentTextSearch::find(const PDFContentContainer& container, const QString& query, const PDFContentTextSearchOptions& options)
{
    return find(container, getTextObjects(container), query, options, 0, nullptr, nullptr);
}

bool PDFContentTextSearch::isWordCharacter(char32_t codePoint)
{
    return QChar::isLetterOrNumber(codePoint) || QChar::isMark(codePoint);
}

std::vector<std::pair<PDFContentTextSearchPart, QString>> PDFContentTextSearch::getReplacementOrder(const std::vector<PDFContentTextSearchMatch>& matches, const QString& replacement)
{
    struct Entry
    {
        size_t group = 0;
        PDFContentTextSearchPart part;
        QString text;
    };

    std::map<PDFContentNodeId, size_t> groups;
    std::vector<Entry> entries;
    for (const PDFContentTextSearchMatch& match : matches)
    {
        for (size_t i = 0; i < match.parts.size(); ++i)
        {
            const PDFContentTextSearchPart& part = match.parts[i];
            const size_t group = groups.emplace(part.textObject, groups.size()).first->second;
            entries.push_back(Entry{ group, part, i == 0 ? replacement : QString() });
        }
    }

    std::stable_sort(entries.begin(), entries.end(), [](const Entry& left, const Entry& right)
    {
        if (left.group != right.group)
        {
            return left.group < right.group;
        }
        return left.part.textStart > right.part.textStart;
    });

    std::vector<std::pair<PDFContentTextSearchPart, QString>> result;
    result.reserve(entries.size());
    for (Entry& entry : entries)
    {
        result.emplace_back(std::move(entry.part), std::move(entry.text));
    }
    return result;
}

PDFContentCommandPointer PDFContentTextSearch::createReplaceCommand(const PDFContentEditSession* session,
                                                                    const PDFContentContainerKey& container,
                                                                    const PDFContentTextSearchPart& part,
                                                                    const QString& text,
                                                                    QString* errorText)
{
    const PDFContentNodeReference reference{ container, part.textObject };
    const PDFContentTextModel model = session ? PDFContentTextCommands::getModel(session, reference) : PDFContentTextModel();
    if (!model.isValid())
    {
        if (errorText)
        {
            *errorText = tr("The text of the match does not exist any more. Search again.");
        }
        return nullptr;
    }

    const QString modelText = model.getText();
    size_t firstItem = 0;
    size_t itemCount = 0;
    if (part.textStart < 0 || part.textLength <= 0 || part.textStart + part.textLength > modelText.size() ||
        modelText.mid(part.textStart, part.textLength) != part.text ||
        !PDFContentTextSearchHelper::getItemRange(modelText, model.getTextItems(), part.textStart, part.textLength, &firstItem, &itemCount))
    {
        if (errorText)
        {
            *errorText = tr("The text of the match was changed since the search. Search again.");
        }
        return nullptr;
    }

    return PDFContentTextCommands::createReplaceText(reference, firstItem, itemCount, text, std::nullopt);
}

/// The search of a session with its forms (findInSession, FX9 R11-4): the matches of one container and the uses of
/// forms in it, in the order of its content
class PDFContentTextSearchSessionHelper
{
public:
    /// A use of a form in a container
    struct Use
    {
        PDFContentNodeId id;
        size_t order = 0;                   ///< The place of the use in the walk of its container
        PDFContentContainerKey form;
        QTransform useMatrix;               ///< The override and the current transformation matrix of the use (the default space of the form is mapped by /Matrix x this)
    };

    /// The search of one container (made once per container for the whole walk)
    struct Result
    {
        std::vector<PDFContentTextSearchMatch> matches;
        std::vector<size_t> orders;         ///< The place of each match (of the text object of its first part)
        std::vector<Use> uses;
        bool isTruncated = false;
    };

    explicit PDFContentTextSearchSessionHelper(const PDFContentEditSession* session, const QString& query, const PDFContentTextSearchOptions& options, size_t maximumMatches) :
        m_session(session),
        m_query(query),
        m_options(options),
        m_maximumMatches(maximumMatches)
    {

    }

    /// Expands the matches of a container and of the forms it uses into \p result (the recursion follows the
    /// nesting of the forms, at most MAXIMUM_FORM_DEPTH levels)
    void expand(const PDFContentContainerKey& key, const QTransform& toSearched, PDFContentNodeId outermostUse, int depth, std::vector<PDFContentContainerKey>* path)
    {
        const Result* searched = getResult(key);
        if (!searched)
        {
            return;
        }
        if (searched->isTruncated)
        {
            m_isTruncated = true;
        }

        // The matches and the uses merged by their places in the content (both are ascending)
        size_t matchIndex = 0;
        size_t useIndex = 0;
        while (matchIndex < searched->matches.size() || useIndex < searched->uses.size())
        {
            if (m_matches.size() >= m_maximumMatches)
            {
                // At least one more match may follow
                m_isTruncated = m_isTruncated || matchIndex < searched->matches.size() || useIndex < searched->uses.size();
                return;
            }

            const bool isMatchNext = useIndex >= searched->uses.size() ||
                                     (matchIndex < searched->matches.size() && searched->orders[matchIndex] <= searched->uses[useIndex].order);
            if (isMatchNext)
            {
                PDFContentTextSearchMatch match = searched->matches[matchIndex++];
                match.container = key;
                match.formUse = outermostUse;
                if (depth > 0)
                {
                    match.boundingRect = QRectF();
                    for (PDFContentTextSearchPart& part : match.parts)
                    {
                        for (QPolygonF& quad : part.quads)
                        {
                            quad = toSearched.map(quad);
                            match.boundingRect |= quad.boundingRect();
                        }
                    }
                }
                m_matches.push_back(std::move(match));
                continue;
            }

            const Use& use = searched->uses[useIndex++];
            if (depth + 1 > PDFContentTextSearch::MAXIMUM_FORM_DEPTH || m_useCount >= PDFContentTextSearch::MAXIMUM_FORM_USES ||
                std::find(path->cbegin(), path->cend(), use.form) != path->cend())
            {
                // Too deep, over the budget, or a form, which contains itself
                continue;
            }
            ++m_useCount;

            const PDFContentContainerPointer form = m_session->getContainer(use.form);
            if (!form)
            {
                if (std::find(m_missingForms.cbegin(), m_missingForms.cend(), use.form) == m_missingForms.cend())
                {
                    m_missingForms.push_back(use.form);
                }
                continue;
            }

            path->push_back(use.form);
            expand(use.form, form->getMatrix() * use.useMatrix * toSearched, depth == 0 ? use.id : outermostUse, depth + 1, path);
            path->pop_back();
        }
    }

    std::vector<PDFContentTextSearchMatch> takeMatches() { return std::move(m_matches); }
    const std::vector<PDFContentContainerKey>& getMissingForms() const { return m_missingForms; }
    bool isTruncated() const { return m_isTruncated; }

private:
    /// The search of a container: once per container (the visited set of the walk is the map of the results)
    const Result* getResult(const PDFContentContainerKey& key)
    {
        auto it = m_results.find(key);
        if (it != m_results.end())
        {
            return &it->second;
        }

        const PDFContentContainerPointer container = m_session->getContainer(key);
        if (!container || !container->getRoot())
        {
            return nullptr;
        }

        // One walk over the tree in the order of the content (iterative, each node once, not deeper than the builder
        // goes): the text objects and the uses of forms, which are not hidden in the editor (nor by an ancestor)
        Result result;
        std::vector<PDFContentNodeId> textObjects;
        std::map<PDFContentNodeId, size_t> orders;
        struct Entry
        {
            const PDFContentNode* node = nullptr;
            int depth = 0;
        };
        std::vector<Entry> stack;
        stack.push_back(Entry{ container->getRoot().get(), 0 });
        size_t order = 0;
        while (!stack.empty())
        {
            const Entry entry = stack.back();
            stack.pop_back();
            const PDFContentNode* node = entry.node;
            ++order;

            if (node->getKind() != PDFContentNodeKind::Root && m_session->isNodeHidden(PDFContentNodeReference{ key, node->getId() }))
            {
                continue;
            }

            if (node->getKind() == PDFContentNodeKind::TextObject)
            {
                textObjects.push_back(node->getId());
                orders[node->getId()] = order;
                continue;
            }

            if (node->getKind() == PDFContentNodeKind::FormUse && node->getData().xobject.isValid())
            {
                Use use;
                use.id = node->getId();
                use.order = order;
                use.form = PDFContentContainerKey::createForm(node->getData().xobject);
                use.useMatrix = node->getState() ? node->getState()->getCurrentTransformationMatrix() : QTransform();
                const std::optional<PDFContentStateOverride> override = container->getEffectiveOverride(node->getId());
                if (override)
                {
                    use.useMatrix = override->transform * use.useMatrix;
                }
                result.uses.push_back(std::move(use));
                continue;
            }

            if (entry.depth >= PDFContentContainer::MAXIMUM_DEPTH + 2)
            {
                continue;
            }
            const std::vector<PDFContentNodePointer>& children = node->getChildren();
            for (auto childIt = children.rbegin(); childIt != children.rend(); ++childIt)
            {
                stack.push_back(Entry{ childIt->get(), entry.depth + 1 });
            }
        }

        result.matches = PDFContentTextSearch::find(*container, textObjects, m_query, m_options, m_maximumMatches, nullptr, &result.isTruncated);
        result.orders.reserve(result.matches.size());
        for (const PDFContentTextSearchMatch& match : result.matches)
        {
            const auto orderIt = match.parts.empty() ? orders.cend() : orders.find(match.parts.front().textObject);
            result.orders.push_back(orderIt != orders.cend() ? orderIt->second : 0);
        }
        return &m_results.emplace(key, std::move(result)).first->second;
    }

    const PDFContentEditSession* m_session = nullptr;
    QString m_query;
    PDFContentTextSearchOptions m_options;
    size_t m_maximumMatches = 0;
    std::map<PDFContentContainerKey, Result> m_results;
    std::vector<PDFContentTextSearchMatch> m_matches;
    std::vector<PDFContentContainerKey> m_missingForms;
    size_t m_useCount = 0;
    bool m_isTruncated = false;
};

std::vector<PDFContentTextSearchMatch> PDFContentTextSearch::findInSession(const PDFContentEditSession* session,
                                                                           const PDFContentContainerKey& key,
                                                                           const QString& query,
                                                                           const PDFContentTextSearchOptions& options,
                                                                           size_t maximumMatches,
                                                                           std::vector<PDFContentContainerKey>* missingForms,
                                                                           bool* isTruncated)
{
    if (missingForms)
    {
        missingForms->clear();
    }
    if (isTruncated)
    {
        *isTruncated = false;
    }
    if (!session || query.size() > MAXIMUM_QUERY_LENGTH || query.trimmed().isEmpty())
    {
        return { };
    }

    PDFContentTextSearchSessionHelper helper(session, query, options, maximumMatches > 0 ? maximumMatches : MAXIMUM_MATCHES);
    std::vector<PDFContentContainerKey> path{ key };
    helper.expand(key, QTransform(), PDFContentNodeId(), 0, &path);
    if (missingForms)
    {
        *missingForms = helper.getMissingForms();
    }
    if (isTruncated)
    {
        *isTruncated = helper.isTruncated();
    }
    return helper.takeMatches();
}

PDFContentCommandPointer PDFContentTextSearch::createReplaceCommand(const PDFContentEditSession* session,
                                                                    const PDFContentContainerKey& container,
                                                                    const std::vector<std::pair<PDFContentTextSearchPart, QString>>& parts,
                                                                    std::vector<bool>* isIncluded,
                                                                    QString* errorText)
{
    if (isIncluded)
    {
        isIncluded->assign(parts.size(), false);
    }
    if (parts.empty())
    {
        if (errorText)
        {
            *errorText = tr("The text of the match does not exist any more. Search again.");
        }
        return nullptr;
    }

    const PDFContentNodeReference reference{ container, parts.front().first.textObject };
    const PDFContentTextModel model = session ? PDFContentTextCommands::getModel(session, reference) : PDFContentTextModel();
    if (!model.isValid())
    {
        if (errorText)
        {
            *errorText = tr("The text of the match does not exist any more. Search again.");
        }
        return nullptr;
    }

    // One model for every part (R11-9); each part is checked against it as createReplaceCommand checks one
    const QString modelText = model.getText();
    const std::vector<size_t> textItems = model.getTextItems();
    std::vector<std::tuple<size_t, size_t, QString>> ranges;
    ranges.reserve(parts.size());
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const PDFContentTextSearchPart& part = parts[i].first;
        size_t firstItem = 0;
        size_t itemCount = 0;
        if (part.textObject != reference.node || part.textStart < 0 || part.textLength <= 0 || part.textStart + part.textLength > modelText.size() ||
            modelText.mid(part.textStart, part.textLength) != part.text ||
            !PDFContentTextSearchHelper::getItemRange(modelText, textItems, part.textStart, part.textLength, &firstItem, &itemCount))
        {
            continue;
        }
        ranges.emplace_back(firstItem, itemCount, parts[i].second);
        if (isIncluded)
        {
            (*isIncluded)[i] = true;
        }
    }

    if (ranges.empty())
    {
        if (errorText)
        {
            *errorText = tr("The text of the match was changed since the search. Search again.");
        }
        return nullptr;
    }
    return PDFContentTextCommands::createReplaceTextParts(reference, std::move(ranges));
}

}   // namespace pdf
