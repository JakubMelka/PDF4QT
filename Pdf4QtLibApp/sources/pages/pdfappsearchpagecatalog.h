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

#ifndef PDFAPPSEARCHPAGECATALOG_H
#define PDFAPPSEARCHPAGECATALOG_H

#include "pdfappglobal.h"
#include "pdfapproute.h"
#include "pdfapproutetable.h"
#include "pdfapptoolcollections.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace pdf
{

/// Page of the application found by the global search (group Pages): a page, a
/// section of Settings, a collection of tools or a part of a page with an anchor
class PDF4QTLIBAPPSHARED_EXPORT PDFAppSearchablePage
{
public:
    /// Pattern of the route table, which the page comes from ("/settings/{section}")
    QString pattern;

    /// Route, which the result opens (a redirect is followed: /settings opens
    /// /settings/general), so two pages with one target have equal routes
    PDFAppRoute route;

    /// Title of the page in the language of the user interface ("About")
    QString title;

    /// Subtitle of the page, for a part of a page with the page before it
    /// ("Settings · Voice used by Read Aloud.")
    QString subtitle;

    /// Icon of the navigation (of the sidebar, of Settings) or of the collection
    QString iconName;

    /// Searched texts, translated and English
    QStringList titles;
    QStringList keywords;
    QStringList descriptions;
};

/// Route of the table, which the global search does not offer as a page
class PDF4QTLIBAPPSHARED_EXPORT PDFAppSearchLeftOutRoute
{
public:
    const char* pattern = "";   ///< Pattern of the route table
    const char* reason = "";    ///< Why it is no page of the search (documentation, not translated)
};

/// Pages of the application for the global search. The pages are taken from the
/// table of the routes (PDFAppRouteTable::createDefault), the sections of Settings
/// from their registry and the collections of tools from the collections of the
/// user; here are only the words of the pages. A new page of the table without a
/// parameter is offered by its title at once, the test of the catalog then asks for
/// its words; a new route with a parameter has to be offered or left out here.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppSearchPageCatalog
{
public:
    PDFAppSearchPageCatalog() = delete;

    static constexpr const char* TRANSLATION_CONTEXT = "pdf::PDFAppSearchPageCatalog";

    /// Pages in the order of the navigation, the sections of Settings after Settings,
    /// the \p collections after the pages of the collections
    static std::vector<PDFAppSearchablePage> getPages(const std::vector<PDFAppToolCollection>& collections);

    /// Routes of the table, which are not offered, with the reasons
    static const std::vector<PDFAppSearchLeftOutRoute>& getLeftOutRoutes();

    /// The route is one of getLeftOutRoutes
    static bool isLeftOut(const QString& pattern);

private:
    /// Table of the routes (one per process, the factories are not needed)
    static const PDFAppRouteTable& getRouteTable();
};

}   // namespace pdf

#endif // PDFAPPSEARCHPAGECATALOG_H
