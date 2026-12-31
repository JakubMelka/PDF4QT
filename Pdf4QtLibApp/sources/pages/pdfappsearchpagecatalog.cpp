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

#include "pdfappsearchpagecatalog.h"
#include "pdfappaboutpage.h"
#include "pdfappbuiltintoolcollections.h"
#include "pdfappsettingssection.h"
#include "pdfappworkspace.h"

#include <QCoreApplication>

namespace pdf
{

/// Helpers of the catalog of the pages
class PDFAppSearchPageCatalogHelper
{
public:
    PDFAppSearchPageCatalogHelper() = delete;

    /// Words of a page of the route table
    struct Words
    {
        const char* pattern;
        const char* context;    ///< Context of the title and of the subtitle (the class of the page)
        const char* title;      ///< Title of the page, when it differs from the title of the route (nullptr = the same)
        const char* subtitle;   ///< Subtitle of the header of the page
        const char* keywords;   ///< Comma separated words (context PDFAppSearchPageCatalog)
        const char* iconName;   ///< Icon of a page without an item of the navigation (nullptr = the icon of its item)
    };

    static const std::vector<Words>& getWords()
    {
        static const std::vector<Words> words =
        {
            { "/home", "pdf::PDFAppHomePage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppHomePage", "A fast, modern and open-source PDF editor for Windows, Linux and macOS."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "start, start page, main page, welcome, overview"), nullptr },
            { "/open", "pdf::PDFAppOpenPage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppOpenPage", "Open a PDF document from your computer, a recent folder or a saved workspace."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "file, browse, load, folder, workspace"), nullptr },
            { "/recent", "pdf::PDFAppRecentPage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppRecentPage", "Documents, folders and workspaces you opened recently, with the page where you stopped reading."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "history, last files, recent files, reopen, pinned, workspaces"), nullptr },
            { "/tools", "pdf::PDFAppToolsPage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppToolsPage", "Every PDF4QT tool in one place. Search, browse by category, and pin the ones you use most."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "catalog, features, functions, categories, pinned"), nullptr },
            { "/tools/collections", "pdf::PDFAppToolCollectionsPage",
              QT_TRANSLATE_NOOP("pdf::PDFAppToolCollectionsPage", "Manage collections"),
              QT_TRANSLATE_NOOP("pdf::PDFAppToolCollectionsPage", "Group the tools you use for one task. Collections stay on the Tools page."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "groups of tools, workflow, favorites, edit collection"), "layers" },
            { "/tools/collections/new", "pdf::PDFAppToolCollectionsPage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppToolCollectionsPage", "Group the tools you use for one task. Collections stay on the Tools page."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "create collection, add collection, workflow"), "layers" },
#ifndef PDF4QT_NO_MCP
            { "/ai", "pdf::PDFAppAiPage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppAiPage", "Let AI assistants work with your documents through the built-in MCP server."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "assistant, mcp, server, artificial intelligence, model context protocol, claude, chatgpt"), nullptr },
#endif
            { "/whats-new", "pdf::PDFAppWhatsNewPage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppWhatsNewPage", "What changed in the latest PDF4QT release: new tools, improvements and fixed issues."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "whats new, release notes, changes, changelog, news, new features, update"), nullptr },
            { "/about", "pdf::PDFAppAboutPage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppAboutPage", "PDF4QT, its author, the build you are running and the open-source libraries it is made of."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "version, license, libraries, author, build, copyright, website"), nullptr },
            { "/support", "pdf::PDFAppSupportPage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppSupportPage", "Get help, watch video tutorials and join the community."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "bug, issue, help, feature request, discussion, report a problem, question, contact, github"), nullptr },
            { "/sponsor", "pdf::PDFAppSponsorPage", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppSponsorPage", "PDF4QT is free and open source. Your support keeps it that way and gives it time to grow."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "donate, donation, contribute, funding, money"), nullptr },
            { "/settings", "pdf::PDFAppSearchPageCatalog", nullptr,
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "How PDF4QT looks and works: all sections of the settings."),
              QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "preferences, options, configuration, customize"), nullptr }
        };
        return words;
    }

    static const Words* findWords(const QString& pattern)
    {
        for (const Words& words : getWords())
        {
            if (pattern == QLatin1String(words.pattern))
            {
                return &words;
            }
        }
        return nullptr;
    }

    /// Adds the translated and the English text (once, when equal)
    static void addText(QStringList& texts, const char* context, const char* source)
    {
        if (!source || !*source)
        {
            return;
        }
        addText(texts, QCoreApplication::translate(context, source), QString::fromUtf8(source));
    }

    static void addText(QStringList& texts, const QString& translated, const QString& source)
    {
        for (const QString& text : { translated, source })
        {
            if (!text.isEmpty() && !texts.contains(text))
            {
                texts << text;
            }
        }
    }

    /// Adds the translated and the English comma separated keywords
    static void addKeywords(QStringList& texts, const char* keywords)
    {
        QStringList both;
        addText(both, PDFAppSearchPageCatalog::TRANSLATION_CONTEXT, keywords);
        for (const QString& text : std::as_const(both))
        {
            for (const QString& part : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
            {
                const QString keyword = part.trimmed();
                if (!keyword.isEmpty() && !texts.contains(keyword))
                {
                    texts << keyword;
                }
            }
        }
    }

    /// "Settings · Voice used by Read Aloud."
    static QString getSubtitle(const QString& page, const QString& text)
    {
        if (page.isEmpty() || text.isEmpty())
        {
            return page + text;
        }
        return QCoreApplication::translate("pdf::PDFAppSearchEngine", QT_TRANSLATE_NOOP("pdf::PDFAppSearchEngine", "%1 · %2")).arg(page, text);
    }

    /// The entry is a page itself: a page of the Home tab without a parameter
    static bool isPage(const PDFAppRouteEntry& entry)
    {
        return entry.tabKind == PDFAppTabKind::Home && entry.subject == PDFAppRouteSubject::Page && entry.parameters.empty();
    }

    /// Target of the route: a redirect of the table is followed
    static PDFAppRoute getTarget(const PDFAppRouteTable& table, const PDFAppRoute& route)
    {
        const PDFAppRouteMatch match = table.match(route);
        return match.result == PDFAppRouteMatch::Result::Redirect ? match.redirectedRoute : route;
    }

    static PDFAppSearchablePage createPage(const PDFAppRouteTable& table, const PDFAppRouteEntry& entry)
    {
        PDFAppSearchablePage page;
        page.pattern = entry.pattern;
        page.route = getTarget(table, PDFAppRoute::parse(entry.pattern));
        page.title = entry.getTitle();
        page.iconName = PDFAppSidebar::getIconName(entry.navItem);

        const Words* words = findWords(entry.pattern);
        if (words && words->title)
        {
            page.title = QCoreApplication::translate(words->context, words->title);
            addText(page.titles, words->context, words->title);

            // The title of the route finds the page too
            addText(page.keywords, entry.getTitle(), QString::fromUtf8(entry.title));
        }
        else
        {
            addText(page.titles, entry.getTitle(), QString::fromUtf8(entry.title));
        }

        if (words)
        {
            page.subtitle = QCoreApplication::translate(words->context, words->subtitle);
            addText(page.descriptions, words->context, words->subtitle);
            addKeywords(page.keywords, words->keywords);
            if (words->iconName)
            {
                page.iconName = QString::fromLatin1(words->iconName);
            }
        }
        return page;
    }

    /// The table of the libraries of About (/about#third-party)
    static PDFAppSearchablePage createThirdParty(const PDFAppSearchablePage& about)
    {
        const char* title = QT_TRANSLATE_NOOP("pdf::PDFAppAboutPage", "Third-party libraries");
        const char* subtitle = QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "The open-source libraries of PDF4QT, their versions and licenses");

        PDFAppSearchablePage page;
        page.pattern = about.pattern;
        page.route = PDFAppRoutes::about(QString::fromLatin1(PDFAppAboutPage::THIRD_PARTY_ANCHOR));
        page.title = QCoreApplication::translate("pdf::PDFAppAboutPage", title);
        page.subtitle = getSubtitle(about.title, QCoreApplication::translate(PDFAppSearchPageCatalog::TRANSLATION_CONTEXT, subtitle));
        page.iconName = about.iconName;
        addText(page.titles, "pdf::PDFAppAboutPage", title);
        addText(page.descriptions, PDFAppSearchPageCatalog::TRANSLATION_CONTEXT, subtitle);
        addKeywords(page.keywords, QT_TRANSLATE_NOOP("pdf::PDFAppSearchPageCatalog", "licenses, components, dependencies, notices"));
        return page;
    }

    static PDFAppSearchablePage createSettingsSection(const PDFAppSettingsSectionInfo& info, const PDFAppSearchablePage& settings)
    {
        // The words of the filter of Settings and the summary of the navigation
        // ("Language, theme, documents") are the keywords of the section
        const char* context = PDFAppSettingsSectionRegistry::TRANSLATION_CONTEXT;

        PDFAppSearchablePage page;
        page.pattern = QStringLiteral("/settings/{section}");
        page.route = PDFAppRoutes::settings(info.id);
        page.title = info.getTitle();
        page.subtitle = getSubtitle(settings.title, info.getSubtitle());
        page.iconName = info.iconName;
        addText(page.titles, context, info.title);
        page.keywords = info.keywords;
        addText(page.keywords, context, info.navigationSubtitle);
        page.keywords << settings.titles;
        addText(page.descriptions, context, info.subtitle);
        return page;
    }

    static PDFAppSearchablePage createCollection(const PDFAppToolCollection& collection, const PDFAppSearchablePage& tools)
    {
        // The page Tools with the tools of the collection (as its card opens it), not
        // the editor of the collection
        const char* kind = QT_TRANSLATE_NOOP("pdf::PDFAppRouteTable", "Tool collection");

        PDFAppSearchablePage page;
        page.pattern = tools.pattern;
        page.route = PDFAppRoutes::tools(QString(), QString(), collection.routeId);
        page.title = collection.name;
        page.subtitle = getSubtitle(tools.title, QCoreApplication::translate("pdf::PDFAppRouteTable", kind));
        page.iconName = collection.iconName;
        const PDFAppBuiltinToolCollection* builtin = PDFAppBuiltinToolCollections::findCollection(collection.builtinId);
        addText(page.titles, collection.name, builtin && builtin->getName() == collection.name ? builtin->getSourceName() : QString());
        addText(page.keywords, "pdf::PDFAppRouteTable", kind);
        return page;
    }
};

const PDFAppRouteTable& PDFAppSearchPageCatalog::getRouteTable()
{
    static const PDFAppRouteTable table = PDFAppRouteTable::createDefault();
    return table;
}

std::vector<PDFAppSearchablePage> PDFAppSearchPageCatalog::getPages(const std::vector<PDFAppToolCollection>& collections)
{
    using Helper = PDFAppSearchPageCatalogHelper;

    std::vector<PDFAppSearchablePage> pages;
    const PDFAppRouteTable& table = getRouteTable();
    for (const PDFAppRouteEntry& entry : table.getEntries())
    {
        if (!Helper::isPage(entry) || isLeftOut(entry.pattern))
        {
            continue;
        }

        const PDFAppSearchablePage page = Helper::createPage(table, entry);
        pages.push_back(page);

        // The parts of the page
        if (entry.pattern == QLatin1String("/tools"))
        {
            for (const PDFAppToolCollection& collection : collections)
            {
                pages.push_back(Helper::createCollection(collection, page));
            }
        }
        else if (entry.pattern == QLatin1String("/about"))
        {
            pages.push_back(Helper::createThirdParty(page));
        }
        else if (entry.pattern == QLatin1String("/settings"))
        {
            for (const PDFAppSettingsSectionInfo& section : PDFAppSettingsSectionRegistry::getSections())
            {
                pages.push_back(Helper::createSettingsSection(section, page));
            }
        }
    }
    return pages;
}

const std::vector<PDFAppSearchLeftOutRoute>& PDFAppSearchPageCatalog::getLeftOutRoutes()
{
    static const std::vector<PDFAppSearchLeftOutRoute> routes =
    {
        { "/", "The root is the page Home, which is offered as /home" },
        { "/tools/collections/{collectionId}", "The editor of one collection: a collection is offered as the page Tools with its tools, the editor by Manage collections" },
        { "/tools/{toolId}", "The start page of a tool is a result of the group Tools" },
        { "/whats-new/{version}", "An earlier release is chosen on the page What's New" },
        { "/whats-new/{version}/notes", "The release notes are opened from the page What's New" },
        { "/help/{topic}", "The topics of the user manual are results of the group Help" },
        { "/search", "The results of the search itself" },
        { "/document/{documentId}", "The tab of an open document" },
        { "/document/{documentId}/properties/{section}", "A page of an open document" },
        { "/document/{documentId}/tool/{toolId}", "A tool on an open document" },
        { "/tool/{toolId}/{instanceId}", "The tab of a running tool" }
    };
    return routes;
}

bool PDFAppSearchPageCatalog::isLeftOut(const QString& pattern)
{
    for (const PDFAppSearchLeftOutRoute& route : getLeftOutRoutes())
    {
        if (pattern == QLatin1String(route.pattern))
        {
            return true;
        }
    }
    return false;
}

}   // namespace pdf
