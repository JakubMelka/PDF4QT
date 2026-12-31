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

#include "appasyncdialogs.h"
#include "appdocumentfixture.h"
#include "applocaleguard.h"

#include "pdfappautorefresh.h"
#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentloader.h"
#include "pdfappdocumentpage.h"
#include "pdfappdocumentregistry.h"
#include "pdfappmainwindow.h"
#include "pdfappdocumentpanel.h"
#include "pdfappdocumentpanelcommands.h"
#include "pdfappdocumentpanels_attachments.h"
#include "pdfappdocumentpanels_bookmarks.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappdocumentpanels_layers.h"
#include "pdfappdocumentpanels_notes.h"
#include "pdfappdocumentpanels_outline.h"
#include "pdfappdocumentpanels_thumbnails.h"
#include "pdfappdocumentsidebar.h"
#include "pdfappdocumentstatusbar.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfappdocumentview.h"
#include "pdfappnavigator.h"
#include "pdfapproute.h"
#include "pdfapptooldocumentpage.h"
#include "pdfapptoolgui_insert.h"
#include "pdfapptoolgui_manage.h"
#include "pdfapptoolgui_pages.h"
#include "pdfapptoolgui_split.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolparametermodel.h"
#include "pdfdocumenttool_manage.h"
#include "pdfdocumenttoolshell.h"
#include "pdfappundostack.h"
#include "pdfappviewstate.h"
#include "pdfbookmarkrepository.h"
#include "pdfdatabasestatement.h"
#include "pdfsettingdefinitions.h"
#include "pdfsettingsrepository.h"

#include "pdfcatalog.h"
#include "pdfcomponentpanels.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttooltablewriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfoptionalcontent.h"
#include "pdfrecentrepository.h"
#include "pdfsecurityhandler.h"
#include "pdfmessagebox.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QSlider>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStringListModel>
#include <QThread>
#include <QToolButton>
#include <QtTest>

#include <limits>
#include <numeric>

/// Package C of step 3: the sidebar, the navigation panels, the personal
/// bookmarks and their repository, the commands of the package
class AppDocumentPanelsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    void panelRegistry();
    void sidebarFrame();
    void sidebarHeaderApi();
    void sidebarIconSize();
    void sidebarRequestedBeforeReady();
    void documentPanel_data();
    void documentPanel();
    void documentPanelUnavailable_data();
    void documentPanelUnavailable();
    void documentPanelSetting();
    void documentPanelReopened();
    void documentPanelOnce();
    void documentPanelHiddenSidebar();
    void documentPanelBeforeReady_data();
    void documentPanelBeforeReady();
    void documentPanelBeforeDocument();
    void documentPanelOfMemoryDocuments();
    void documentPanelInTool();
    void sidebarThemeAndDirection();
    void sidebarMinimalWindow();
    void thumbnails();
    void thumbnailKeysPerTab();
    void thumbnailResizeReplacesRequestsWithinBudget();
    void thumbnailsSelectionAndSync();
    void thumbnailsSizeSlider();
    void thumbnailsContextMenu();
    void thumbnailsRotateUndoLocked();
    void thumbnailsLargeDocument();
    void thumbnailsRightClickRotate_data();
    void thumbnailsRightClickRotate();
    void thumbnailsRightClickSelection();
    void thumbnailsMenuDocumentChanged();
    void thumbnailsRightPageOfRow_data();
    void thumbnailsRightPageOfRow();
    void rotateKeepsCanvasPage();
    void outline();
    void outlineHostile();
    void layers();
    void thumbnailsLayersAfterResetToSameDocument();
    void layersKeptOverReset();
    void outlineSamePage();
    void annotationListsShared();
    void listGeometry();
    void attachmentsList();
    void attachmentsSave();
    void attachmentsSaveFileDialog();
    void attachmentsOpen();
    void attachmentsOpenEncrypted();
    void attachmentsMarkOfTheWeb();
    void attachmentsRefused();
    void attachmentsFileNames();
    void attachmentsDeletedDuringWrite();
    void attachmentsDocumentChanged();
    void bookmarkRepository();
    void bookmarkRepositoryHostileRows();
    void bookmarkJson();
    void bookmarksPanel();
    void bookmarksCommands();
    void bookmarksAutoGenerate();
    void bookmarksExportImport();
    void bookmarksFileDialogs();
    void bookmarksOtherConnection();
    void bookmarksRenameMoveRemove();
    void bookmarksMenuAfterReload();
    void bookmarksEncryptedTitle();
    void notes();
    void notesFilterAndHostile();
    void itemViewSignalsFromEventLoop();
    void deletionMatrix();
    void deletionFromOwnSignals_data();
    void deletionFromOwnSignals();
    void screenshots();
};

/// Samples and helpers of the test
class PanelsTestHelper
{
public:
    PanelsTestHelper() = delete;

    static pdf::PDFObject name(const char* value) { return pdf::PDFObject::createName(QByteArray(value)); }
    static pdf::PDFObject text(const QString& value) { return pdf::PDFObjectFactory::createTextString(value); }
    static pdf::PDFObject reference(pdf::PDFObjectReference value) { return pdf::PDFObject::createReference(value); }

    static pdf::PDFObject array(std::initializer_list<pdf::PDFObject> items)
    {
        pdf::PDFArrayBuilder builder;
        for (const pdf::PDFObject& item : items)
        {
            builder.appendItem(item);
        }
        return pdf::PDFObject::createArray(std::move(builder));
    }

    static pdf::PDFObject dictionary(std::initializer_list<std::pair<const char*, pdf::PDFObject>> entries)
    {
        pdf::PDFDictionaryBuilder builder;
        for (const auto& entry : entries)
        {
            builder.setEntry(pdf::PDFInplaceOrMemoryString(entry.first), entry.second);
        }
        return pdf::PDFObject::createDictionary(std::move(builder));
    }

    static pdf::PDFObject stream(QByteArray data)
    {
        pdf::PDFDictionaryBuilder builder;
        builder.setEntry(pdf::PDFInplaceOrMemoryString("Type"), name("EmbeddedFile"));
        builder.setEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(data.size()));
        return pdf::PDFObject::createStream(pdf::PDFStream(std::move(builder), std::move(data)));
    }

    static QString write(pdf::PDFDocumentBuilder& builder, const QString& folder, const QString& fileName)
    {
        pdf::PDFDocument document = builder.build();
        const QString path = QDir(folder).absoluteFilePath(fileName);
        return pdftest::AppDocumentSamples::write(document, path) ? path : QString();
    }

    /// Attachments with the given names (each "data of <name>")
    static QString attachments(const QString& folder, const QString& fileName, const QStringList& names)
    {
        pdf::PDFDocumentBuilder builder;
        builder.appendPage(QRectF(0, 0, 300, 400));
        pdf::PDFArrayBuilder namesArray;
        for (const QString& attachmentName : names)
        {
            const pdf::PDFObjectReference data = builder.addObject(stream(QByteArray("data of ") + attachmentName.toUtf8()));
            const pdf::PDFObjectReference file = builder.addObject(dictionary({ { "Type", name("Filespec") }, { "F", text(attachmentName) }, { "UF", text(attachmentName) },
                                                                                { "EF", dictionary({ { "F", reference(data) } }) } }));
            namesArray.appendItem(text(attachmentName));
            namesArray.appendItem(reference(file));
        }
        const pdf::PDFObject embeddedFiles = dictionary({ { "Names", pdf::PDFObject::createArray(std::move(namesArray)) } });
        builder.setCatalogNames(builder.addObject(dictionary({ { "EmbeddedFiles", embeddedFiles } })));
        return write(builder, folder, fileName);
    }

    /// Attachments with the given names and data
    static QString attachmentFiles(const QString& folder, const QString& fileName, const std::vector<std::pair<QString, QByteArray>>& files)
    {
        pdf::PDFDocumentBuilder builder;
        builder.appendPage(QRectF(0, 0, 300, 400));
        pdf::PDFArrayBuilder namesArray;
        for (const auto& file : files)
        {
            const pdf::PDFObjectReference data = builder.addObject(stream(file.second));
            const pdf::PDFObjectReference specification = builder.addObject(dictionary({ { "Type", name("Filespec") }, { "F", text(file.first) }, { "UF", text(file.first) },
                                                                                         { "EF", dictionary({ { "F", reference(data) } }) } }));
            namesArray.appendItem(text(file.first));
            namesArray.appendItem(reference(specification));
        }
        const pdf::PDFObject embeddedFiles = dictionary({ { "Names", pdf::PDFObject::createArray(std::move(namesArray)) } });
        builder.setCatalogNames(builder.addObject(dictionary({ { "EmbeddedFiles", embeddedFiles } })));
        return write(builder, folder, fileName);
    }

    static QByteArray readFile(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    /// Document tab of the window, whose document has no file and the title
    static pdf::PDFAppDocumentTab* findMemoryTab(pdftest::AppDocumentFixture& fixture, const QString& title)
    {
        for (pdf::PDFAppDocumentTab* tab : fixture.window->getDocumentTabs())
        {
            if (tab->getDocument() && tab->getDocument()->getFilePath().isEmpty() && tab->getDocument()->getTitle() == title)
            {
                return tab;
            }
        }
        return nullptr;
    }

    /// A copy \p fileName of the file \p source with /PageMode and /ViewerPreferences /NonFullScreenPageMode of the
    /// catalog (ISO 32000-2, Tables 29 and 147), an empty text = the entry is missing; encrypted by the user password
    /// of the samples, when \p isEncrypted
    static QString withPageMode(const QString& source, const QString& fileName, const QByteArray& pageMode, const QByteArray& nonFullScreenPageMode = QByteArray(), bool isEncrypted = false)
    {
        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
        const pdf::PDFDocument document = reader.readFromFile(source);
        if (source.isEmpty() || reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
        {
            return QString();
        }

        pdf::PDFDocumentBuilder builder(&document);
        if (!pageMode.isEmpty())
        {
            builder.mergeTo(builder.getCatalogReference(), dictionary({ { "PageMode", name(pageMode.constData()) } }));
        }
        if (!nonFullScreenPageMode.isEmpty())
        {
            builder.mergeTo(builder.getCatalogReference(), dictionary({ { "ViewerPreferences", dictionary({ { "NonFullScreenPageMode", name(nonFullScreenPageMode.constData()) } }) } }));
        }
        if (isEncrypted)
        {
            pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
            settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
            settings.userPassword = pdftest::AppDocumentSamples::getUserPassword();
            settings.ownerPassword = pdftest::AppDocumentSamples::getOwnerPassword();
            settings.permissions = 0xFFFFFFFCu;
            builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
        }
        return write(builder, QFileInfo(source).absolutePath(), fileName);
    }

    /// The view state of the file in Recent
    static pdf::PDFAppViewState storedState(pdftest::AppDocumentFixture& fixture, const QString& path)
    {
        const std::optional<pdf::PDFRecentFile> file = fixture.context->getRecent().getFile(QFileInfo(path).canonicalFilePath());
        return file ? pdf::PDFAppViewState::fromText(file->viewState) : pdf::PDFAppViewState();
    }

    static pdf::PDFObject xyz(pdf::PDFObjectReference page, double top)
    {
        return array({ reference(page), name("XYZ"), pdf::PDFObject::createNull(), pdf::PDFObject::createReal(top), pdf::PDFObject::createNull() });
    }

    /// Outline: two items of page 1 (tops 390, 150), three items of page 2 (tops
    /// 380, 200, 50) and one of page 3 (Fit)
    static QString sharedPageOutline(const QString& folder, bool isEncrypted)
    {
        pdf::PDFDocumentBuilder builder;
        std::vector<pdf::PDFObjectReference> pages;
        for (int i = 0; i < 3; ++i)
        {
            pages.push_back(builder.appendPage(QRectF(0, 0, 300, 400)));
        }

        struct Entry
        {
            const char* title;
            int page;
            double top;
        };
        const std::vector<Entry> entries =
        {
            { "Cover top", 0, 390.0 }, { "Cover middle", 0, 150.0 },
            { "First of page 2", 1, 380.0 }, { "Second of page 2", 1, 200.0 }, { "Third of page 2", 1, 50.0 },
            { "Chapter of page 3", 2, -1.0 }
        };

        const pdf::PDFObjectReference root = builder.addObject(pdf::PDFObject());
        std::vector<pdf::PDFObjectReference> items;
        for (size_t i = 0; i < entries.size(); ++i)
        {
            items.push_back(builder.addObject(pdf::PDFObject()));
        }
        for (size_t i = 0; i < entries.size(); ++i)
        {
            pdf::PDFDictionaryBuilder item;
            item.setEntry(pdf::PDFInplaceOrMemoryString("Title"), text(QString::fromLatin1(entries[i].title)));
            item.setEntry(pdf::PDFInplaceOrMemoryString("Parent"), reference(root));
            const pdf::PDFObjectReference page = pages[size_t(entries[i].page)];
            item.setEntry(pdf::PDFInplaceOrMemoryString("Dest"), entries[i].top < 0.0 ? array({ reference(page), name("Fit") }) : xyz(page, entries[i].top));
            if (i > 0)
            {
                item.setEntry(pdf::PDFInplaceOrMemoryString("Prev"), reference(items[i - 1]));
            }
            if (i + 1 < entries.size())
            {
                item.setEntry(pdf::PDFInplaceOrMemoryString("Next"), reference(items[i + 1]));
            }
            builder.setObject(items[i], pdf::PDFObject::createDictionary(std::move(item)));
        }
        builder.setObject(root, dictionary({ { "Type", name("Outlines") }, { "First", reference(items.front()) }, { "Last", reference(items.back()) },
                                             { "Count", pdf::PDFObject::createInteger(pdf::PDFInteger(entries.size())) } }));
        builder.setOutline(root);

        if (isEncrypted)
        {
            pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
            settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
            settings.userPassword = pdftest::AppDocumentSamples::getUserPassword();
            settings.ownerPassword = pdftest::AppDocumentSamples::getOwnerPassword();
            settings.permissions = 0xFFFFFFFCu;
            builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
        }
        return write(builder, folder, isEncrypted ? QStringLiteral("shared-page-outline-encrypted.pdf") : QStringLiteral("shared-page-outline.pdf"));
    }

    /// Top of the view in the coordinates of the page (as the outline panel)
    static double viewTop(pdf::PDFAppDocumentView* view, pdf::PDFInteger page)
    {
        QPointF point;
        QWidget* widget = view->getPdfWidget()->getDrawWidget()->getWidget();
        return view->getProxy()->getPageUnderPoint(QPoint(widget->width() / 2, 0), &point) == page ? point.y() : std::numeric_limits<double>::infinity();
    }

    /// 4 pages: text notes on pages 1 (two) and 3, a highlight on page 3, a link (not listed) on page 2
    static QString notes(const QString& folder)
    {
        pdf::PDFDocumentBuilder builder;
        std::vector<pdf::PDFObjectReference> pages;
        for (int i = 0; i < 4; ++i)
        {
            pages.push_back(builder.appendPage(QRectF(0, 0, 300, 400)));
        }
        builder.createAnnotationText(pages[0], QRectF(10, 10, 20, 20), pdf::TextAnnotationIcon::Comment, QStringLiteral("Jakub Melka"), QString(), QStringLiteral("Add the source of this statistic."), false);
        builder.createAnnotationText(pages[0], QRectF(40, 10, 20, 20), pdf::TextAnnotationIcon::Note, QStringLiteral("Jane Novak"), QString(), QStringLiteral("Check these numbers\nagainst the report."), false);
        builder.createAnnotationLink(pages[1], QRectF(10, 10, 50, 20), QStringLiteral("https://example.com/"), pdf::LinkHighlightMode::Invert);
        builder.createAnnotationText(pages[2], QRectF(10, 10, 20, 20), pdf::TextAnnotationIcon::Comment, QStringLiteral("Peter Dvorak"), QString(), QStringLiteral("The colors of the chart."), false);
        builder.createAnnotationHighlight(pages[2], QRectF(50, 50, 100, 20), QColor(Qt::yellow), QStringLiteral("Jane Novak"), QString(), QStringLiteral("Important"));
        return write(builder, folder, QStringLiteral("notes.pdf"));
    }

    /// Outline with a cycle-free but hostile structure: an item without an action,
    /// an item to a page of another document, a deep chain, control characters
    static QString hostileOutline(const QString& folder)
    {
        pdf::PDFDocumentBuilder builder;
        std::vector<pdf::PDFObjectReference> pages;
        for (int i = 0; i < 3; ++i)
        {
            pages.push_back(builder.appendPage(QRectF(0, 0, 300, 400)));
        }

        pdf::PDFObjectReference root = builder.addObject(dictionary({ { "Type", name("Outlines") } }));
        const int depth = 300;
        std::vector<pdf::PDFObjectReference> items;
        for (int i = 0; i < depth; ++i)
        {
            items.push_back(builder.addObject(dictionary({ })));
        }
        for (int i = 0; i < depth; ++i)
        {
            pdf::PDFDictionaryBuilder item;
            item.setEntry(pdf::PDFInplaceOrMemoryString("Title"), text(i == 0 ? QStringLiteral("Bad\x01\x02 title\nwith lines") : QStringLiteral("Level %1").arg(i)));
            item.setEntry(pdf::PDFInplaceOrMemoryString("Parent"), reference(i == 0 ? root : items[size_t(i - 1)]));
            if (i % 2 == 0)
            {
                item.setEntry(pdf::PDFInplaceOrMemoryString("Dest"), array({ reference(pages[size_t(i % 3)]), name("Fit") }));
            }
            else if (i == 1)
            {
                item.setEntry(pdf::PDFInplaceOrMemoryString("Dest"), array({ pdf::PDFObject::createInteger(99999), name("Fit") }));
            }
            if (i + 1 < depth)
            {
                item.setEntry(pdf::PDFInplaceOrMemoryString("First"), reference(items[size_t(i + 1)]));
                item.setEntry(pdf::PDFInplaceOrMemoryString("Last"), reference(items[size_t(i + 1)]));
                item.setEntry(pdf::PDFInplaceOrMemoryString("Count"), pdf::PDFObject::createInteger(1));
            }
            builder.setObject(items[size_t(i)], pdf::PDFObject::createDictionary(std::move(item)));
        }
        builder.setObject(root, dictionary({ { "Type", name("Outlines") }, { "First", reference(items.front()) }, { "Last", reference(items.front()) },
                                             { "Count", pdf::PDFObject::createInteger(1) } }));
        builder.setOutline(root);
        return write(builder, folder, QStringLiteral("hostile-outline.pdf"));
    }

    /// Reads the file into the document (a document of a standalone view)
    static bool load(pdf::PDFAppDocument* document, const QString& path)
    {
        QFile file(path);
        if (!document || !file.open(QIODevice::ReadOnly))
        {
            return false;
        }
        const QByteArray data = file.readAll();
        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        pdf::PDFDocument pdfDocument = reader.readFromBuffer(data);
        if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
        {
            return false;
        }
        document->setLoaded(pdf::PDFDocumentPointer(new pdf::PDFDocument(std::move(pdfDocument))), data, QFileInfo(path).canonicalFilePath(), false);
        return document->isReady();
    }

    /// Replaces the document of the tab by the content of the file (one undo step,
    /// as a change of another package)
    static bool replaceDocument(pdf::PDFAppDocumentTab* tab, const QString& path)
    {
        pdf::PDFAppDocument* document = tab ? tab->getDocument() : nullptr;
        QFile file(path);
        if (!document || !file.open(QIODevice::ReadOnly))
        {
            return false;
        }
        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        pdf::PDFDocument pdfDocument = reader.readFromBuffer(file.readAll());
        if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
        {
            return false;
        }
        const pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(std::move(pdfDocument)));
        const pdf::PDFModifiedDocument modified(pointer, document->getOptionalContentActivity(), pdf::PDFModifiedDocument::Reset);
        return document->commit(modified, QStringLiteral("Replace"), document->getVersion(), pdf::PDFAppChangeSource::User);
    }

    static pdf::PDFAppDocumentSidebar* sidebar(pdf::PDFAppDocumentTab* tab)
    {
        return tab && tab->getView() ? tab->getView()->getSidebar() : nullptr;
    }

    template<typename T>
    static T* panel(pdf::PDFAppDocumentTab* tab, const QString& id)
    {
        pdf::PDFAppDocumentSidebar* bar = sidebar(tab);
        if (!bar || !bar->showPanel(id))
        {
            return nullptr;
        }
        return qobject_cast<T*>(bar->findPanel(id));
    }

    static int countVisiblePictures(pdf::PDFAppThumbnailsPanel* thumbnails)
    {
        int count = 0;
        QListView* view = thumbnails->getListView();
        for (int row = 0; row < thumbnails->getModel()->rowCount(); ++row)
        {
            const QRect rect = view->visualRect(thumbnails->getModel()->index(row));
            if (rect.isValid() && rect.intersects(view->viewport()->rect()) && thumbnails->getModel()->hasPicture(row))
            {
                ++count;
            }
        }
        return count;
    }

    static int countVisibleRows(pdf::PDFAppThumbnailsPanel* thumbnails)
    {
        int count = 0;
        QListView* view = thumbnails->getListView();
        for (int row = 0; row < thumbnails->getModel()->rowCount(); ++row)
        {
            const QRect rect = view->visualRect(thumbnails->getModel()->index(row));
            if (rect.isValid() && rect.intersects(view->viewport()->rect()))
            {
                ++count;
            }
        }
        return count;
    }

    static QAction* findAction(QMenu* menu, const QString& objectName)
    {
        for (QAction* action : menu->actions())
        {
            if (action->objectName() == objectName)
            {
                return action;
            }
        }
        return nullptr;
    }

    static pdf::PDFMessageBox* findMessageBox(const QString& objectName)
    {
        for (QWidget* widget : QApplication::topLevelWidgets())
        {
            if (pdf::PDFMessageBox* box = qobject_cast<pdf::PDFMessageBox*>(widget))
            {
                if (box->isVisible() && (objectName.isEmpty() || box->objectName() == objectName))
                {
                    return box;
                }
            }
        }
        return nullptr;
    }

    /// Pages of different sizes: every third page (1, 4, 7, ...) landscape 600 x 300,
    /// the others portrait 300 x 400
    static QString mixedPages(const QString& folder, int pageCount)
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            builder.appendPage(i % 3 == 1 ? QRectF(0, 0, 600, 300) : QRectF(0, 0, 300, 400));
        }
        return write(builder, folder, QStringLiteral("mixed-pages.pdf"));
    }

    /// Pages 300 x 400 with the page labels "P-1", "P-2", ... (the status bar shows its
    /// page item for a document with page labels only)
    static QString labeledPages(const QString& folder, int pageCount)
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            builder.appendPage(QRectF(0, 0, 300, 400));
        }
        const pdf::PDFObject labels = dictionary({ { "Nums", array({ pdf::PDFObject::createInteger(0), dictionary({ { "S", name("D") }, { "P", text(QStringLiteral("P-")) } }) }) } });
        builder.mergeTo(builder.getCatalogReference(), dictionary({ { "PageLabels", labels } }));
        return write(builder, folder, QStringLiteral("labeled-pages.pdf"));
    }

    /// The page shown to the user: the page index of the view, the text of the page
    /// field of the toolbar and the page item of the status bar of a document of
    /// labeledPages ("8 | P-9 | Page 9 (P-9) of 30" for the page index 8)
    static QString displayedPage(pdf::PDFAppDocumentView* view)
    {
        return QStringLiteral("%1 | %2 | %3").arg(view->getDisplayedPageIndex()).arg(view->getToolbar()->getPageField()->text(), view->getStatusBar()->getPageText());
    }

    static QString displayedPage(pdf::PDFInteger pageIndex, int pageCount)
    {
        return QStringLiteral("%1 | P-%2 | Page %2 (P-%2) of %3").arg(pageIndex).arg(pageIndex + 1).arg(pageCount);
    }

    /// Pages of the document with the given rotation
    static std::vector<pdf::PDFInteger> rotatedPages(const pdf::PDFAppDocument* document, pdf::PageRotation rotation)
    {
        std::vector<pdf::PDFInteger> pages;
        const pdf::PDFCatalog* catalog = document->getDocument()->getCatalog();
        for (size_t i = 0; i < catalog->getPageCount(); ++i)
        {
            if (catalog->getPage(i)->getPageRotation() == rotation)
            {
                pages.push_back(pdf::PDFInteger(i));
            }
        }
        return pages;
    }

    /// Top of the page on the canvas (pixels of the draw widget, NaN when the page is not shown)
    static double pageTop(pdf::PDFAppDocumentView* view, pdf::PDFInteger pageIndex)
    {
        const pdf::PDFWidgetSnapshot snapshot = view->getProxy()->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
        return item ? item->rect.top() : std::numeric_limits<double>::quiet_NaN();
    }

    /// Scrolls the list to the page and clicks its thumbnail by the right button (rightClickAt)
    static QMenu* rightClickThumbnail(pdf::PDFAppThumbnailsPanel* thumbnails, int pageIndex, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QListView* list = thumbnails->getListView();
        const QModelIndex index = thumbnails->getModel()->index(pageIndex);
        list->scrollTo(index);
        pdftest::AppDocumentFixture::settle();
        return rightClickAt(thumbnails, list->visualRect(index).center(), modifiers);
    }

    /// A right click by the mouse at the point of the viewport of the thumbnails as
    /// Windows sends it: the pointer moves there, press, release, then the context menu
    /// event (the event loop runs between them). \returns the open context menu.
    static QMenu* rightClickAt(pdf::PDFAppThumbnailsPanel* thumbnails, QPoint position, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QListView* list = thumbnails->getListView();
        if (!list->viewport()->rect().contains(position))
        {
            return nullptr;
        }
        QTest::mouseMove(list->viewport(), position);
        QTest::mousePress(list->viewport(), Qt::RightButton, modifiers, position);
        pdftest::AppDocumentFixture::settle();
        QTest::mouseRelease(list->viewport(), Qt::RightButton, modifiers, position);
        pdftest::AppDocumentFixture::settle();
        QContextMenuEvent event(QContextMenuEvent::Mouse, position, list->viewport()->mapToGlobal(position), modifiers);
        QApplication::sendEvent(list->viewport(), &event);
        pdftest::AppDocumentFixture::settle();
        QMenu* menu = thumbnails->findChild<QMenu*>(QStringLiteral("thumbnailsContextMenu"));
        return menu && menu->isVisible() ? menu : nullptr;
    }

    /// A left click by the mouse on the thumbnail of the page (the list scrolled to it first)
    static void clickThumbnail(pdf::PDFAppThumbnailsPanel* thumbnails, int pageIndex, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QListView* list = thumbnails->getListView();
        const QModelIndex index = thumbnails->getModel()->index(pageIndex);
        list->scrollTo(index);
        pdftest::AppDocumentFixture::settle();
        const QPoint position = list->visualRect(index).center();
        QTest::mouseMove(list->viewport(), position);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, modifiers, position);
        pdftest::AppDocumentFixture::settle();
    }

    /// The page is seen in the canvas (its rectangle intersects the draw widget)
    static bool isOnCanvas(pdf::PDFAppDocumentView* view, pdf::PDFInteger pageIndex)
    {
        const pdf::PDFWidgetSnapshot snapshot = view->getProxy()->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
        return item && item->rect.intersects(QRectF(view->getPdfWidget()->getDrawWidget()->getWidget()->geometry()));
    }

    /// Clicks the item of the open menu by the mouse (as the user)
    static bool clickMenuItem(QMenu* menu, const QString& objectName)
    {
        QAction* action = menu ? findAction(menu, objectName) : nullptr;
        if (!action || !action->isEnabled())
        {
            return false;
        }
        const QPoint position = menu->actionGeometry(action).center();
        QSignalSpy spy(action, &QAction::triggered);
        QTest::mouseMove(menu, position);
        QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, position);
        pdftest::AppDocumentFixture::settle();
        return spy.count() == 1;
    }

    static void restoreHandlers()
    {
        pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
        pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
    }
};

/// Panel of the test, optionally with its own header and a header widget
class TestPanel : public pdf::PDFAppDocumentPanel
{
public:
    explicit TestPanel(QString id, bool ownHeader, QWidget* parent) : pdf::PDFAppDocumentPanel(parent), m_id(std::move(id)), m_ownHeader(ownHeader) { }

    virtual QString getId() const override { return m_id; }
    virtual QString getTitle() const override { return QStringLiteral("Test %1").arg(m_id); }
    virtual QString getSubtitle() const override { return QStringLiteral("Subtitle %1").arg(m_id); }
    virtual QString getIconName() const override { return QStringLiteral("info"); }
    virtual bool hasOwnHeader() const override { return m_ownHeader; }
    virtual QWidget* createHeaderWidget(QWidget* parent) override
    {
        QToolButton* button = new QToolButton(parent);
        button->setObjectName(QStringLiteral("headerOf_%1").arg(m_id));
        return button;
    }

private:
    QString m_id;
    bool m_ownHeader = false;
};

/// Factory of the panel of the test
class TestPanelFactory : public pdf::PDFAppDocumentPanelFactory
{
public:
    explicit TestPanelFactory(QString id, int order, bool ownHeader = false) : m_id(std::move(id)), m_order(order), m_ownHeader(ownHeader) { }

    virtual QString getId() const override { return m_id; }
    virtual int getOrder() const override { return m_order; }
    virtual pdf::PDFAppDocumentPanel* createPanel(QWidget* parent) const override { return new TestPanel(m_id, m_ownHeader, parent); }

private:
    QString m_id;
    int m_order;
    bool m_ownHeader;
};

void AppDocumentPanelsTest::initTestCase()
{
    // The style of the application (the scroll bars over the content, the sizes of the design)
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
}

void AppDocumentPanelsTest::cleanup()
{
    PanelsTestHelper::restoreHandlers();
}

void AppDocumentPanelsTest::panelRegistry()
{
    pdf::PDFAppDocumentPanelRegistry registry;
    QVERIFY(registry.registerFactory(std::make_shared<TestPanelFactory>(QStringLiteral("b"), 20)));
    QVERIFY(registry.registerFactory(std::make_shared<TestPanelFactory>(QStringLiteral("a"), 10)));
    QVERIFY(!registry.registerFactory(std::make_shared<TestPanelFactory>(QStringLiteral("a"), 30)));
    QVERIFY(!registry.registerFactory(nullptr));
    QVERIFY(!registry.registerFactory(std::make_shared<TestPanelFactory>(QString(), 30)));

    const std::vector<const pdf::PDFAppDocumentPanelFactory*> factories = registry.getFactories();
    QCOMPARE(factories.size(), size_t(2));
    QCOMPARE(factories[0]->getId(), QStringLiteral("a"));
    QVERIFY(registry.findFactory(QStringLiteral("b")));
    QVERIFY(!registry.findFactory(QStringLiteral("c")));

    // The defaults of the base: available, a tab, no title / icon (the panel tells them)
    QVERIFY(factories[0]->hasSidebarTab());
    QVERIFY(factories[0]->isAvailable(nullptr));
    QVERIFY(factories[0]->getTitle().isEmpty());
    QVERIFY(factories[0]->getIconName().isEmpty());

    // The navigation panels of package C in the order of the design (193:884)
    const pdf::PDFAppDocumentPanelRegistry defaults = pdf::PDFAppDocumentPanelRegistry::createDefault();
    const QStringList expected = { QStringLiteral("outline"), QStringLiteral("thumbnails"), QStringLiteral("layers"), QStringLiteral("attachments"),
                                   QStringLiteral("bookmarks"), QStringLiteral("notes") };
    QStringList found;
    for (const pdf::PDFAppDocumentPanelFactory* factory : defaults.getFactories())
    {
        QVERIFY(!factory->getId().isEmpty());
        if (expected.contains(factory->getId()))
        {
            found << factory->getId();
            QVERIFY(!factory->getTitle().isEmpty());
            QVERIFY(!factory->getIconName().isEmpty());
            QVERIFY(factory->hasSidebarTab());
        }
    }
    QCOMPARE(found, expected);
    QCOMPARE(defaults.findFactory(QStringLiteral("thumbnails"))->getIconName(), QStringLiteral("pages"));
    QCOMPARE(defaults.findFactory(QStringLiteral("outline"))->getIconName(), QStringLiteral("list"));
    QCOMPARE(defaults.findFactory(QStringLiteral("notes"))->getIconName(), QStringLiteral("message-square"));
}

void AppDocumentPanelsTest::sidebarFrame()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 3));
    QVERIFY(tab);
    pdf::PDFAppDocumentSidebar* sidebar = PanelsTestHelper::sidebar(tab);
    QVERIFY(sidebar);
    fixture.settle();

    // The default panel: thumbnails (193:756)
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("thumbnails"));
    QCOMPARE(sidebar->getHeaderTitle(), QStringLiteral("Thumbnails"));
    QCOMPARE(sidebar->getHeaderSubtitle(), QStringLiteral("3 pages"));
    QVERIFY(sidebar->getTabButton(QStringLiteral("thumbnails"))->isChecked());

    // Tabs without content are hidden (Sidebar tab 190:619)
    QVERIFY(sidebar->isTabVisible(QStringLiteral("thumbnails")));
    QVERIFY(sidebar->isTabVisible(QStringLiteral("bookmarks")));
    QVERIFY(!sidebar->isTabVisible(QStringLiteral("outline")));
    QVERIFY(!sidebar->isTabVisible(QStringLiteral("layers")));
    QVERIFY(!sidebar->isTabVisible(QStringLiteral("attachments")));
    QVERIFY(!sidebar->isTabVisible(QStringLiteral("notes")));
    QVERIFY(!sidebar->showPanel(QStringLiteral("outline")));
    QVERIFY(!sidebar->showPanel(QStringLiteral("unknown")));
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("thumbnails"));

    // Geometry of 193:884 / 193:917: tabs 32 at x 12, y 10; header at least 44
    QToolButton* thumbnailsTab = sidebar->getTabButton(QStringLiteral("thumbnails"));
    QCOMPARE(thumbnailsTab->size(), QSize(32, 32));
    QCOMPARE(thumbnailsTab->mapTo(sidebar, QPoint(0, 0)).y(), 10);
    QVERIFY(sidebar->getHeader()->height() >= 44);
    QCOMPARE(sidebar->getHeader()->mapTo(sidebar, QPoint(0, 0)).y(), 48);
    QCOMPARE(thumbnailsTab->toolTip(), QStringLiteral("Thumbnails"));
    QCOMPARE(thumbnailsTab->accessibleName(), QStringLiteral("Thumbnails"));

    // A click on a tab shows the panel and changes the route (?panel=)
    QSignalSpy spy(sidebar, &pdf::PDFAppDocumentSidebar::currentPanelChanged);
    sidebar->getTabButton(QStringLiteral("bookmarks"))->click();
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("bookmarks"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(sidebar->getHeaderTitle(), QStringLiteral("Bookmarks"));
    QVERIFY(sidebar->getHeaderWidget(QStringLiteral("bookmarks"))->isVisible());
    QVERIFY(!sidebar->getHeaderWidget(QStringLiteral("thumbnails"))->isVisible());
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("bookmarks"));

    // Showing the shown panel again does not notify
    QVERIFY(sidebar->showPanel(QStringLiteral("bookmarks")));
    QCOMPARE(spy.count(), 1);

    // The other samples show their tabs
    pdf::PDFAppDocumentTab* outlineTab = fixture.open(pdftest::AppDocumentSamples::outline(fixture.folder()));
    QVERIFY(PanelsTestHelper::sidebar(outlineTab)->isTabVisible(QStringLiteral("outline")));
    pdf::PDFAppDocumentTab* layersTab = fixture.open(pdftest::AppDocumentSamples::layers(fixture.folder()));
    QVERIFY(PanelsTestHelper::sidebar(layersTab)->isTabVisible(QStringLiteral("layers")));
    pdf::PDFAppDocumentTab* attachmentsTab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
    QVERIFY(PanelsTestHelper::sidebar(attachmentsTab)->isTabVisible(QStringLiteral("attachments")));
    // The file attachment annotation is a note too
    QVERIFY(PanelsTestHelper::sidebar(attachmentsTab)->isTabVisible(QStringLiteral("notes")));
}

void AppDocumentPanelsTest::sidebarHeaderApi()
{
    pdftest::AppDocumentFixture fixture;
    // A standalone view, deleted at the end of the function on purpose (a deliberate synchronous deletion)
    std::unique_ptr<pdf::PDFAppDocumentView, pdftest::AppDocumentFixture::DeleteNow> view(new pdf::PDFAppDocumentView(fixture.context.get()));
    view->resize(1000, 700);
    view->show();
    pdf::PDFAppDocumentSidebar* sidebar = view->getSidebar();

    // The registry of the sidebar is the default one; a panel of another package
    // (the search results) is tested by its own test. Here the frame: a panel with
    // its own header hides the common header, the header widget follows its panel.
    QVERIFY(sidebar->getHeader());
    QVERIFY(sidebar->getRegistry().findFactory(QStringLiteral("thumbnails")));

    const pdf::PDFAppDocumentPanelFactory* searchFactory = sidebar->getRegistry().findFactory(QStringLiteral("search"));
    if (searchFactory && !searchFactory->hasSidebarTab())
    {
        QVERIFY(!sidebar->getTabButton(QStringLiteral("search")));
    }

    // A panel without a document is shown at once (requested) and its header
    QVERIFY(sidebar->showPanel(QStringLiteral("bookmarks")));
    QCOMPARE(sidebar->getHeaderTitle(), QStringLiteral("Bookmarks"));
    QPointer<QWidget> header = sidebar->getHeaderWidget(QStringLiteral("bookmarks"));
    QVERIFY(header);

    // A deleted panel deletes its header widget (a deliberate synchronous deletion)
    pdftest::AppDocumentFixture::deleteNow(sidebar->findPanel(QStringLiteral("bookmarks")));
    pdftest::AppDocumentFixture::settle();
    QVERIFY(!header);
    QVERIFY(!sidebar->findPanel(QStringLiteral("bookmarks")));

    // It is created again
    QVERIFY(sidebar->showPanel(QStringLiteral("bookmarks")));
    QVERIFY(sidebar->findPanel(QStringLiteral("bookmarks")));
    QVERIFY(sidebar->getHeaderWidget(QStringLiteral("bookmarks")));
}

void AppDocumentPanelsTest::sidebarIconSize()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppDocumentSidebar* sidebar = PanelsTestHelper::sidebar(tab);
    QToolButton* button = sidebar->getTabButton(QStringLiteral("thumbnails"));
    QCOMPARE(button->size(), QSize(32, 32));

    const QList<std::pair<QString, int>> sizes = { { QStringLiteral("small"), 28 }, { QStringLiteral("large"), 36 }, { QStringLiteral("veryLarge"), 40 }, { QStringLiteral("medium"), 32 } };
    for (const auto& size : sizes)
    {
        QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::viewingSidebarIconSize(), size.first).isError());
        QTRY_COMPARE(button->size(), QSize(size.second, size.second));
    }
}

void AppDocumentPanelsTest::sidebarRequestedBeforeReady()
{
    pdftest::AppDocumentFixture fixture;
    const QString path = pdftest::AppDocumentSamples::outline(fixture.folder());

    // Standalone views, deleted at the end of the function on purpose (deliberate synchronous deletions; the
    // document loads under the view outside of any scope)
    std::unique_ptr<pdf::PDFAppDocumentView, pdftest::AppDocumentFixture::DeleteNow> view(new pdf::PDFAppDocumentView(fixture.context.get()));
    pdf::PDFAppDocument* document = new pdf::PDFAppDocument(fixture.context.get(), view.get());
    view->setDocument(document);
    view->resize(1000, 700);
    view->show();

    // Before the document is ready, every panel may be requested (?panel= of the route)
    QVERIFY(view->showPanel(QStringLiteral("outline")));
    QVERIFY(!view->getSidebar()->isTabVisible(QStringLiteral("outline")));

    QVERIFY(PanelsTestHelper::load(document, path));
    pdftest::AppDocumentFixture::settle();
    QCOMPARE(view->getCurrentPanelId(), QStringLiteral("outline"));
    QVERIFY(view->getSidebar()->isTabVisible(QStringLiteral("outline")));

    // A requested panel without content falls back to the thumbnails
    std::unique_ptr<pdf::PDFAppDocumentView, pdftest::AppDocumentFixture::DeleteNow> view2(new pdf::PDFAppDocumentView(fixture.context.get()));
    pdf::PDFAppDocument* document2 = new pdf::PDFAppDocument(fixture.context.get(), view2.get());
    view2->setDocument(document2);
    QVERIFY(view2->showPanel(QStringLiteral("layers")));
    QVERIFY(PanelsTestHelper::load(document2, path));
    pdftest::AppDocumentFixture::settle();
    QCOMPARE(view2->getCurrentPanelId(), QStringLiteral("thumbnails"));

    // The document destroyed before the view (a deliberate synchronous deletion)
    pdftest::AppDocumentFixture::deleteNow(document2);
    pdftest::AppDocumentFixture::settle();
    QVERIFY(!view2->getSidebar()->isTabVisible(QStringLiteral("thumbnails")));
}

void AppDocumentPanelsTest::documentPanel_data()
{
    QTest::addColumn<QByteArray>("pageMode");
    QTest::addColumn<QByteArray>("nonFullScreenPageMode");
    QTest::addColumn<QString>("panelId");

    const QByteArray missing;
    const QString outline = QStringLiteral("outline");
    const QString thumbnails = QStringLiteral("thumbnails");
    const QString layers = QStringLiteral("layers");
    const QString attachments = QStringLiteral("attachments");

    // ISO 32000-2, Table 29: /PageMode. UseNone is the default of the format, it says nothing: the default panel
    QTest::newRow("missing") << missing << missing << thumbnails;
    QTest::newRow("UseNone") << QByteArray("UseNone") << missing << thumbnails;
    QTest::newRow("UseOutlines") << QByteArray("UseOutlines") << missing << outline;
    QTest::newRow("UseThumbs") << QByteArray("UseThumbs") << missing << thumbnails;
    QTest::newRow("UseOC") << QByteArray("UseOC") << missing << layers;
    QTest::newRow("UseAttachments") << QByteArray("UseAttachments") << missing << attachments;
    QTest::newRow("unknown") << QByteArray("UseBookmarks") << missing << thumbnails;

    // Table 147: /NonFullScreenPageMode decides for FullScreen (it has no UseAttachments), else it is ignored
    QTest::newRow("FullScreen") << QByteArray("FullScreen") << missing << thumbnails;
    QTest::newRow("FullScreen-UseNone") << QByteArray("FullScreen") << QByteArray("UseNone") << thumbnails;
    QTest::newRow("FullScreen-UseOutlines") << QByteArray("FullScreen") << QByteArray("UseOutlines") << outline;
    QTest::newRow("FullScreen-UseThumbs") << QByteArray("FullScreen") << QByteArray("UseThumbs") << thumbnails;
    QTest::newRow("FullScreen-UseOC") << QByteArray("FullScreen") << QByteArray("UseOC") << layers;
    QTest::newRow("FullScreen-UseAttachments") << QByteArray("FullScreen") << QByteArray("UseAttachments") << thumbnails;
    QTest::newRow("UseOutlines-UseOC") << QByteArray("UseOutlines") << QByteArray("UseOC") << outline;
    QTest::newRow("missing-UseOutlines") << missing << QByteArray("UseOutlines") << thumbnails;
}

void AppDocumentPanelsTest::documentPanel()
{
    QFETCH(QByteArray, pageMode);
    QFETCH(QByteArray, nonFullScreenPageMode);
    QFETCH(QString, panelId);

    // Every panel has content, so only the wish of the document decides
    pdftest::AppDocumentFixture fixture;
    const QString file = PanelsTestHelper::withPageMode(pdftest::AppDocumentSamples::allPanels(fixture.folder()), QStringLiteral("page-mode.pdf"), pageMode, nonFullScreenPageMode);
    QVERIFY(!file.isEmpty());
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab && tab->getDocument()->isReady());
    pdf::PDFAppDocumentSidebar* sidebar = PanelsTestHelper::sidebar(tab);
    for (const QString& id : { QStringLiteral("outline"), QStringLiteral("thumbnails"), QStringLiteral("layers"), QStringLiteral("attachments") })
    {
        QVERIFY2(sidebar->isTabVisible(id), qPrintable(id));
        QCOMPARE(sidebar->getTabButton(id)->isChecked(), id == panelId);
    }
    QCOMPARE(sidebar->getCurrentPanelId(), panelId);
    QCOMPARE(sidebar->getHeaderTitle(), sidebar->getTabButton(panelId)->toolTip());
    QVERIFY(sidebar->findPanel(panelId)->isVisible());

    // The full screen is never turned on by a document
    QVERIFY(!tab->getView()->isFullScreen());
    QVERIFY(!fixture.window->isFullScreenMode());
    QVERIFY(sidebar->isVisible());
}

void AppDocumentPanelsTest::documentPanelUnavailable_data()
{
    QTest::addColumn<QByteArray>("pageMode");
    QTest::addColumn<QByteArray>("nonFullScreenPageMode");
    QTest::addColumn<QString>("panelId");

    QTest::newRow("outline") << QByteArray("UseOutlines") << QByteArray() << QStringLiteral("outline");
    QTest::newRow("layers") << QByteArray("UseOC") << QByteArray() << QStringLiteral("layers");
    QTest::newRow("attachments") << QByteArray("UseAttachments") << QByteArray() << QStringLiteral("attachments");
    QTest::newRow("fullScreen") << QByteArray("FullScreen") << QByteArray("UseOutlines") << QStringLiteral("outline");
}

void AppDocumentPanelsTest::documentPanelUnavailable()
{
    QFETCH(QByteArray, pageMode);
    QFETCH(QByteArray, nonFullScreenPageMode);
    QFETCH(QString, panelId);

    // The document has none of the panels it asks for (its /Outlines has no item): no empty panel, the thumbnails
    pdftest::AppDocumentFixture fixture;
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 300, 400));
    builder.setOutline(builder.addObject(PanelsTestHelper::dictionary({ { "Type", PanelsTestHelper::name("Outlines") }, { "Count", pdf::PDFObject::createInteger(0) } })));
    const QString file = PanelsTestHelper::withPageMode(PanelsTestHelper::write(builder, fixture.folder(), QStringLiteral("empty.pdf")), QStringLiteral("page-mode.pdf"), pageMode, nonFullScreenPageMode);
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab && tab->getDocument()->isReady());
    pdf::PDFAppDocumentSidebar* sidebar = PanelsTestHelper::sidebar(tab);
    QVERIFY(!sidebar->isTabVisible(panelId));
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("thumbnails"));
    QVERIFY(sidebar->findPanel(QStringLiteral("thumbnails"))->isVisible());
}

void AppDocumentPanelsTest::documentPanelSetting()
{
    pdftest::AppDocumentFixture fixture;
    const QString source = pdftest::AppDocumentSamples::outline(fixture.folder());

    // Off: Thumbnails for every document
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::viewingUseDocumentPanel(), false).isError());
    pdf::PDFAppDocumentTab* first = fixture.open(PanelsTestHelper::withPageMode(source, QStringLiteral("first.pdf"), "UseOutlines"));
    QVERIFY(first && first->getDocument()->isReady());
    QCOMPARE(first->getView()->getCurrentPanelId(), QStringLiteral("thumbnails"));

    // On again: the documents opened after the change, the open one keeps its panel
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::viewingUseDocumentPanel(), true).isError());
    fixture.settle();
    QCOMPARE(first->getView()->getCurrentPanelId(), QStringLiteral("thumbnails"));
    pdf::PDFAppDocumentTab* second = fixture.open(PanelsTestHelper::withPageMode(source, QStringLiteral("second.pdf"), "UseOutlines"));
    QVERIFY(second && second->getDocument()->isReady());
    QCOMPARE(second->getView()->getCurrentPanelId(), QStringLiteral("outline"));
}

void AppDocumentPanelsTest::documentPanelReopened()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = PanelsTestHelper::withPageMode(pdftest::AppDocumentSamples::outline(fixture.folder()), QStringLiteral("reopened.pdf"), "UseOutlines");
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab && tab->getDocument()->isReady());
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("outline"));

    // The user switches to Thumbnails: the next opening restores them (Recent), the document asks no more
    PanelsTestHelper::sidebar(tab)->getTabButton(QStringLiteral("thumbnails"))->click();
    QVERIFY(fixture.window->closeTab(tab));
    fixture.settle();
    QCOMPARE(PanelsTestHelper::storedState(fixture, file).panelId, std::make_optional(QStringLiteral("thumbnails")));
    tab = fixture.open(file);
    QVERIFY(tab && tab->getDocument()->isReady());
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("thumbnails"));

    // The stored panel has no content any more: the thumbnails as before, the document was opened already
    QVERIFY(fixture.window->closeTab(tab));
    fixture.settle();
    pdf::PDFAppViewState state = PanelsTestHelper::storedState(fixture, file);
    state.panelId = QStringLiteral("layers");
    QVERIFY(!fixture.context->getRecent().setViewState(QFileInfo(file).canonicalFilePath(), state.toText()).isError());
    tab = fixture.open(file);
    QVERIFY(tab && tab->getDocument()->isReady());
    QVERIFY(!PanelsTestHelper::sidebar(tab)->isTabVisible(QStringLiteral("layers")));
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("thumbnails"));
}

void AppDocumentPanelsTest::documentPanelOnce()
{
    pdftest::AppDocumentFixture fixture;
    const QString source = pdftest::AppDocumentSamples::outline(fixture.folder());
    const QString file = PanelsTestHelper::withPageMode(source, QStringLiteral("once.pdf"), "UseOutlines");
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab && tab->getDocument()->isReady());
    pdf::PDFAppDocumentSidebar* sidebar = PanelsTestHelper::sidebar(tab);
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("outline"));
    sidebar->getTabButton(QStringLiteral("bookmarks"))->click();
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("bookmarks"));

    // A reload of the file (automatic refresh) keeps the panel of the user
    const quint64 version = tab->getDocument()->getVersion();
    QVERIFY(QFile::remove(file));
    QCOMPARE(PanelsTestHelper::withPageMode(source, QStringLiteral("once.pdf"), "UseOutlines"), file);
    QFile changedFile(file);
    QVERIFY(changedFile.open(QIODevice::Append));
    QVERIFY(changedFile.write("\n% Changed\n") > 0);
    changedFile.close();
    pdf::PDFAppAutoRefresh* refresh = tab->findChild<pdf::PDFAppAutoRefresh*>();
    QVERIFY(refresh);
    refresh->checkNow();
    QTRY_VERIFY(tab->getDocument()->getVersion() != version);
    fixture.settle();
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("bookmarks"));

    // Another page of the tab and Back keep it too
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::documentProperties(tab->getDocumentId(), QStringLiteral("fonts")), pdf::PDFAppNavigationMode::Push, tab);
    fixture.settle();
    QVERIFY(!tab->isViewShown());
    QVERIFY(fixture.window->getNavigator()->goBack(tab));
    fixture.settle();
    QVERIFY(tab->isViewShown());
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("bookmarks"));

    // A new content of the document without the shown panel: the thumbnails as before, not the wish
    sidebar->getTabButton(QStringLiteral("outline"))->click();
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("outline"));
    QVERIFY(PanelsTestHelper::replaceDocument(tab, PanelsTestHelper::withPageMode(pdftest::AppDocumentSamples::layers(fixture.folder()), QStringLiteral("other.pdf"), "UseOC")));
    fixture.settle();
    QVERIFY(sidebar->isTabVisible(QStringLiteral("layers")));
    QCOMPARE(sidebar->getCurrentPanelId(), QStringLiteral("thumbnails"));
}

void AppDocumentPanelsTest::documentPanelHiddenSidebar()
{
    pdftest::AppDocumentFixture fixture;
    const QString source = pdftest::AppDocumentSamples::outline(fixture.folder());

    // Settings › General, Show sidebar when opening documents is off: the document chooses the panel, not the sidebar
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::viewingShowSidebar(), false).isError());
    pdf::PDFAppDocumentTab* hidden = fixture.open(PanelsTestHelper::withPageMode(source, QStringLiteral("hidden.pdf"), "UseOutlines"));
    QVERIFY(hidden && hidden->getDocument()->isReady());
    QVERIFY(!hidden->getView()->isSidebarVisible());
    QVERIFY(!hidden->getView()->getSidebar()->isVisible());

    // F4 shows the sidebar with the panel of the document
    fixture.window->getCommandAction(pdf::PDFAppCommands::toggleSidebar())->trigger();
    fixture.settle();
    QVERIFY(hidden->getView()->getSidebar()->isVisible());
    QCOMPARE(hidden->getView()->getCurrentPanelId(), QStringLiteral("outline"));

    // The sidebar hidden in one document (F4) stays hidden at its next opening
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::viewingShowSidebar(), true).isError());
    const QString file = PanelsTestHelper::withPageMode(source, QStringLiteral("toggled.pdf"), "UseOutlines");
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab && tab->getDocument()->isReady());
    QVERIFY(tab->getView()->getSidebar()->isVisible());
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("outline"));
    fixture.window->getCommandAction(pdf::PDFAppCommands::toggleSidebar())->trigger();
    fixture.settle();
    QVERIFY(!tab->getView()->isSidebarVisible());
    QVERIFY(fixture.window->closeTab(tab));
    fixture.settle();
    tab = fixture.open(file);
    QVERIFY(tab && tab->getDocument()->isReady());
    QVERIFY(!tab->getView()->isSidebarVisible());
    QVERIFY(!tab->getView()->getSidebar()->isVisible());

    // It stays hidden, when the tab comes back from another page: the panel in the route of the history is the current one
    pdf::PDFAppDocumentPage* page = qobject_cast<pdf::PDFAppDocumentPage*>(tab->getPage());
    QVERIFY(page);
    page->updateRoute();
    QCOMPARE(tab->getHistory().getCurrentEntry()->route.getQueryValue(QStringLiteral("panel")), QStringLiteral("outline"));
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::documentProperties(tab->getDocumentId(), QStringLiteral("fonts")), pdf::PDFAppNavigationMode::Push, tab);
    fixture.settle();
    QVERIFY(!tab->isViewShown());
    QVERIFY(fixture.window->getNavigator()->goBack(tab));
    fixture.settle();
    QVERIFY(tab->isViewShown());
    QVERIFY(!tab->getView()->isSidebarVisible());
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("outline"));

    // Also when the route of the history has another panel: the panel is chosen, the sidebar stays hidden (F4 shows it)
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::document(tab->getDocumentId(), 1), pdf::PDFAppNavigationMode::Push, tab);
    fixture.settle();
    PanelsTestHelper::sidebar(tab)->getTabButton(QStringLiteral("bookmarks"))->click();
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("bookmarks"));
    tab->getView()->setSidebarVisible(false);
    page = qobject_cast<pdf::PDFAppDocumentPage*>(tab->getPage());
    QVERIFY(page);
    page->updateRoute();
    QVERIFY(fixture.window->getNavigator()->goBack(tab));
    fixture.settle();
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("outline"));
    QVERIFY(!tab->getView()->isSidebarVisible());
    fixture.window->getCommandAction(pdf::PDFAppCommands::toggleSidebar())->trigger();
    fixture.settle();
    QVERIFY(tab->getView()->getSidebar()->findPanel(QStringLiteral("outline"))->isVisible());
}

void AppDocumentPanelsTest::documentPanelBeforeReady_data()
{
    QTest::addColumn<QString>("requestedPanelId");
    QTest::addColumn<QString>("panelId");

    QTest::newRow("nothing") << QString() << QStringLiteral("outline");
    QTest::newRow("bookmarks") << QStringLiteral("bookmarks") << QStringLiteral("bookmarks");
    // The panel asked for has no content: the rule of sidebarRequestedBeforeReady
    QTest::newRow("without-content") << QStringLiteral("layers") << QStringLiteral("thumbnails");
}

void AppDocumentPanelsTest::documentPanelBeforeReady()
{
    QFETCH(QString, requestedPanelId);
    QFETCH(QString, panelId);

    // The document waits for its password: nothing is known about it, the user (a command, a route) may ask for a panel
    pdftest::AppDocumentFixture fixture;
    const QString file = PanelsTestHelper::withPageMode(pdftest::AppDocumentSamples::outline(fixture.folder()), QStringLiteral("password.pdf"), "UseOutlines", QByteArray(), true);
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    QCOMPARE(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);
    QCOMPARE(tab->getView()->getCurrentPanelId(), QString());
    if (!requestedPanelId.isEmpty())
    {
        QVERIFY(tab->getView()->showPanel(requestedPanelId));
    }

    QVERIFY(tab->getLoader()->setPassword(pdftest::AppDocumentSamples::getUserPassword()));
    QTRY_VERIFY_WITH_TIMEOUT(tab->getDocument()->isReady(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    fixture.settle();
    QCOMPARE(tab->getView()->getCurrentPanelId(), panelId);
}

void AppDocumentPanelsTest::documentPanelBeforeDocument()
{
    // A view, which shows a panel before it gets its document, keeps the panel (a standalone view, deleted at the end
    // of the function on purpose, as in sidebarRequestedBeforeReady)
    pdftest::AppDocumentFixture fixture;
    const QString file = PanelsTestHelper::withPageMode(pdftest::AppDocumentSamples::outline(fixture.folder()), QStringLiteral("view.pdf"), "UseOutlines");
    std::unique_ptr<pdf::PDFAppDocumentView, pdftest::AppDocumentFixture::DeleteNow> view(new pdf::PDFAppDocumentView(fixture.context.get()));
    QVERIFY(view->showPanel(QStringLiteral("bookmarks")));
    pdf::PDFAppDocument* document = new pdf::PDFAppDocument(fixture.context.get(), view.get());
    view->setDocument(document);
    QVERIFY(PanelsTestHelper::load(document, file));
    fixture.settle();
    QVERIFY(view->getSidebar()->isTabVisible(QStringLiteral("outline")));
    QCOMPARE(view->getCurrentPanelId(), QStringLiteral("bookmarks"));
}

void AppDocumentPanelsTest::documentPanelOfMemoryDocuments()
{
    pdftest::AppDocumentFixture fixture;

    // Document Report as PDF: its outline is open with the document (PDFDocumentToolTablePdfWriter)
    pdf::PDFDocumentToolTableSection report;
    report.name = QStringLiteral("report");
    report.title = QStringLiteral("Document Report");
    report.addSection(QStringLiteral("overview"), QStringLiteral("Overview"))->addParagraph(QStringLiteral("One paragraph."));
    const pdf::PDFDocumentToolTableWriter::Result result = pdf::PDFDocumentToolTableWriter::write(report, pdf::PDFDocumentToolTableFormat::Pdf, pdf::PDFDocumentToolTableWriter::Options());
    QVERIFY2(!result.data.isEmpty(), qPrintable(result.errorMessage));
    QPointer<pdf::PDFAppDocumentTab> tab = fixture.window->openDocumentFromMemory(result.data, QStringLiteral("report.pdf"), QString());
    QVERIFY(tab);
    QTRY_VERIFY_WITH_TIMEOUT(tab && tab->getDocument()->isReady(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    fixture.settle();
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("outline"));
    QVERIFY(tab->getView()->getSidebar()->findPanel(QStringLiteral("outline"))->isVisible());

    // Edit a Copy opens a new document, which asks again
    PanelsTestHelper::sidebar(tab)->getTabButton(QStringLiteral("thumbnails"))->click();
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(tab->getDocument());
    QVERIFY(copy);
    fixture.settle();
    QVERIFY(copy->getDocument()->isReady());
    QCOMPARE(copy->getView()->getCurrentPanelId(), QStringLiteral("outline"));
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("thumbnails"));
}

void AppDocumentPanelsTest::documentPanelInTool()
{
    // The document opened by the start page of a tool: the view below the tool has the panel of the document
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppOpenRequest request;
    request.filePath = PanelsTestHelper::withPageMode(pdftest::AppDocumentSamples::outline(fixture.folder()), QStringLiteral("tool.pdf"), "UseOutlines");
    request.toolId = QStringLiteral("pages.extract");
    fixture.window->openDocuments(std::vector<pdf::PDFAppOpenRequest>({ request }));
    QTRY_VERIFY_WITH_TIMEOUT(fixture.currentDocumentTab() && fixture.currentDocumentTab()->getDocument()->isReady(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    fixture.settle();
    pdf::PDFAppDocumentTab* tab = fixture.currentDocumentTab();
    pdf::PDFAppToolDocumentPage* toolPage = qobject_cast<pdf::PDFAppToolDocumentPage*>(tab->getPage());
    QVERIFY(toolPage);
    QTRY_VERIFY(tab->getView()->isToolModeActive());
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("outline"));

    toolPage->getShell()->cancel();
    fixture.settle();
    QTRY_VERIFY(!tab->getView()->isToolModeActive());
    QCOMPARE(tab->getView()->getCurrentPanelId(), QStringLiteral("outline"));
    QVERIFY(tab->getView()->getSidebar()->isVisible());
}

void AppDocumentPanelsTest::sidebarThemeAndDirection()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocumentSidebar* sidebar = PanelsTestHelper::sidebar(tab);
    for (const QString& id : { QStringLiteral("thumbnails"), QStringLiteral("attachments"), QStringLiteral("bookmarks"), QStringLiteral("notes") })
    {
        QVERIFY(sidebar->showPanel(id));
        fixture.settle();
    }

    // The background is bg/sidebar and the line border/default at the trailing edge
    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Dark, pdf::PDFThemeColors::Scheme::Light })
    {
        pdf::PDFThemeManager::getInstance()->setScheme(scheme);
        fixture.settle();
        const QImage image = sidebar->grab().toImage();
        const pdf::PDFThemeManager* manager = pdf::PDFThemeManager::getInstance();
        const QPoint probe(image.width() / 2 * image.devicePixelRatio(), (image.height() - 4) * image.devicePixelRatio());
        QCOMPARE(QColor(image.pixel(probe)).name(), manager->getColor(pdf::PDFThemeColors::BgSidebar).name());
        QCOMPARE(QColor(image.pixel(QPoint((image.width() - 1) * image.devicePixelRatio(), 100))).name(), manager->getColor(pdf::PDFThemeColors::BorderDefault).name());
    }

    // Right-to-left: the line at the left edge, the tabs from the right
    QApplication::setLayoutDirection(Qt::RightToLeft);
    fixture.settle();
    const QImage image = sidebar->grab().toImage();
    QCOMPARE(QColor(image.pixel(QPoint(0, 100))).name(), pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::BorderDefault).name());
    QToolButton* first = sidebar->getTabButton(QStringLiteral("thumbnails"));
    QVERIFY(first->mapTo(sidebar, QPoint(0, 0)).x() > sidebar->width() / 2);
    QApplication::setLayoutDirection(Qt::LeftToRight);
}

void AppDocumentPanelsTest::sidebarMinimalWindow()
{
    pdftest::AppDocumentFixture fixture(QSize(720, 480));
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::outline(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocumentSidebar* sidebar = PanelsTestHelper::sidebar(tab);
    for (const QString& id : { QStringLiteral("outline"), QStringLiteral("thumbnails"), QStringLiteral("bookmarks") })
    {
        QVERIFY(sidebar->showPanel(id));
        fixture.settle();
        // The header and the tabs keep their geometry, the content scrolls
        QVERIFY(sidebar->getHeader()->height() >= 44);
        QVERIFY(sidebar->findPanel(id)->height() > 0);
    }
}

void AppDocumentPanelsTest::thumbnails()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 10));
    QVERIFY(tab);
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    QVERIFY(thumbnails);
    QCOMPARE(thumbnails->getModel()->rowCount(), 10);
    QCOMPARE(thumbnails->getModel()->data(thumbnails->getModel()->index(2), Qt::DisplayRole).toString(), QStringLiteral("3"));
    QCOMPARE(thumbnails->getModel()->data(thumbnails->getModel()->index(2), Qt::ToolTipRole).toString(), QStringLiteral("Page 3"));
    QCOMPARE(thumbnails->getSubtitle(), QStringLiteral("10 pages"));
    QVERIFY(!thumbnails->getModel()->data(QModelIndex(), Qt::DisplayRole).isValid());
    QVERIFY(!thumbnails->getModel()->data(thumbnails->getModel()->index(99), Qt::DisplayRole).isValid());

    // The pictures of the visible rows are drawn (placeholder until then)
    QTRY_VERIFY_WITH_TIMEOUT(PanelsTestHelper::countVisiblePictures(thumbnails) == PanelsTestHelper::countVisibleRows(thumbnails), 20000);
    QVERIFY(PanelsTestHelper::countVisibleRows(thumbnails) >= 2);
    QVERIFY(thumbnails->getScheduler()->getDrawnCount() >= 2);
    QVERIFY(thumbnails->getScheduler()->getMaximumPendingCount() <= pdf::PDFAppThumbnailScheduler::MAXIMUM_PENDING_PAGES);

    // Two columns centered in the sidebar (193:929: x 21.5 and 153.5 of 299)
    QListView* view = thumbnails->getListView();
    const QRect first = view->visualRect(thumbnails->getModel()->index(0));
    const QRect second = view->visualRect(thumbnails->getModel()->index(1));
    QVERIFY2(first.top() == second.top(), qPrintable(QStringLiteral("view %1, viewport %2, grid %3 x %4, sidebar %5").arg(view->width()).arg(view->viewport()->width())
                                                     .arg(view->gridSize().width()).arg(view->gridSize().height()).arg(PanelsTestHelper::sidebar(tab)->width())
                                                     + QStringLiteral(" sb %1 %2 overlap %3 margins %4 %5 frame %6").arg(view->verticalScrollBar()->width()).arg(view->verticalScrollBar()->isVisible())
                                                     .arg(view->style()->pixelMetric(QStyle::PM_ScrollView_ScrollBarOverlap, nullptr, view->verticalScrollBar()))
                                                     .arg(view->viewport()->geometry().left()).arg(view->viewport()->geometry().right()).arg(view->frameWidth())));
    QCOMPARE(first.size(), QSize(124, 183));
    const int left = view->viewport()->mapTo(view, first.topLeft()).x();
    const int right = view->width() - view->viewport()->mapTo(view, second.topRight()).x() - 1;
    QVERIFY2(qAbs(left - right) <= 2, qPrintable(QStringLiteral("%1 %2").arg(left).arg(right)));

    // A page label is the text of the item
    pdf::PDFAppDocumentTab* labels = fixture.open(pdftest::AppDocumentSamples::pageLabels(fixture.folder()));
    pdf::PDFAppThumbnailsPanel* labelThumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(labels, QStringLiteral("thumbnails"));
    QCOMPARE(labelThumbnails->getModel()->data(labelThumbnails->getModel()->index(1), Qt::DisplayRole).toString(), QStringLiteral("ii"));
    QCOMPARE(labelThumbnails->getModel()->data(labelThumbnails->getModel()->index(8), Qt::ToolTipRole).toString(), QStringLiteral("Page A-1"));
}

void AppDocumentPanelsTest::thumbnailResizeReplacesRequestsWithinBudget()
{
    pdftest::AppDocumentFixture fixture;
    auto* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("resize.pdf"), 3));
    QVERIFY(tab);

    // Keep the rows visible while changing only the requested image size.
    pdf::PDFAppThumbnailsModel model(nullptr);
    model.setDocument(tab->getDocument()->getDocument(), QStringLiteral("resize"));
    QListView view;
    view.resize(500, 600);
    view.setModel(&model);
    view.show();
    fixture.settle();
    pdf::PDFAppThumbnailScheduler scheduler(&model, &view, nullptr);
    auto request = [&](int size)
    {
        model.setPictureSize(QSize(size, size), view.devicePixelRatioF());
        for (int row = 0; row < model.rowCount(); ++row)
        {
            model.index(row).data(pdf::PDFComponentRoles::PixmapRole);
        }
        scheduler.process();
    };

    // No queued completion is delivered between the requests. All three keys
    // change, but only one 4096-square result fits the pending pixel budget.
    request(64);
    QCOMPARE(scheduler.getPendingCount(), 3);
    request(4096);
    QCOMPARE(scheduler.getPendingCount(), 1);
    request(96);
    QCOMPARE(scheduler.getPendingCount(), 3);
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.getPendingCount(), 0, 10000);
    QCOMPARE(scheduler.getDrawnCount(), 3);
    for (int row = 0; row < model.rowCount(); ++row)
    {
        QVERIFY(model.hasPicture(row));
    }
}

void AppDocumentPanelsTest::thumbnailKeysPerTab()
{
    pdftest::AppDocumentFixture fixture;
    const QString first = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("first.pdf"), 3);
    const QString second = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("second.pdf"), 3);
    pdf::PDFAppDocumentTab* firstTab = fixture.open(first);
    pdf::PDFAppDocumentTab* secondTab = fixture.open(second);
    QVERIFY(firstTab && secondTab);
    pdf::PDFAppThumbnailsPanel* firstPanel = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(firstTab, QStringLiteral("thumbnails"));
    pdf::PDFAppThumbnailsPanel* secondPanel = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(secondTab, QStringLiteral("thumbnails"));

    // Two tabs never share a picture of QPixmapCache (old Editor: "PDF_THUMBNAIL_%1")
    QVERIFY(firstPanel->getModel()->getKey(0) != secondPanel->getModel()->getKey(0));
    QVERIFY(firstPanel->getModel()->getKey(0).contains(firstTab->getDocumentId()));

    // A new version of the document has new keys
    const QString before = secondPanel->getModel()->getKey(1);
    secondPanel->getModel()->invalidatePages({ 1 });
    QVERIFY(secondPanel->getModel()->getKey(1) != before);
    const QString beforeAll = secondPanel->getModel()->getKey(0);
    secondPanel->getModel()->invalidateAll();
    QVERIFY(secondPanel->getModel()->getKey(0) != beforeAll);

    // Hostile values of the model
    secondPanel->getModel()->invalidatePages({ -1, 1000, std::numeric_limits<pdf::PDFInteger>::max() });
    secondPanel->getModel()->setPicture(-5, QPixmap(10, 10));
    secondPanel->getModel()->setPicture(1000, QPixmap(10, 10));
    secondPanel->getModel()->setPicture(0, QPixmap());
    QVERIFY(!secondPanel->getModel()->hasPicture(1000));
    secondPanel->getModel()->setPictureSize(QSize(-1, -1), std::numeric_limits<qreal>::quiet_NaN());
    QCOMPARE(secondPanel->getModel()->getPictureSize(), QSize(108, 148));
}

void AppDocumentPanelsTest::thumbnailsSelectionAndSync()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 12));
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    QVERIFY(thumbnails);
    pdf::PDFAppDocumentView* view = tab->getView();

    // The canvas page is selected (Selected = the page shown)
    view->goToPage(6);
    fixture.settle();
    QTRY_COMPARE(thumbnails->getSelectedPages(), std::vector<pdf::PDFInteger>({ 6 }));
    QVERIFY(view->getSelectedPages() == std::vector<pdf::PDFInteger>({ 6 }));

    // More pages (266:12502): the subtitle and the selection of the view
    thumbnails->selectPages({ 2, 3, 4 });
    QCOMPARE(thumbnails->getSubtitle(), QStringLiteral("3 of 12 pages selected"));
    QCOMPARE(PanelsTestHelper::sidebar(tab)->getHeaderSubtitle(), QStringLiteral("3 of 12 pages selected"));
    QVERIFY(view->getSelectedPages() == std::vector<pdf::PDFInteger>({ 2, 3, 4 }));
    QVERIFY(PanelsTestHelper::sidebar(tab)->getSelectedPages() == std::vector<pdf::PDFInteger>({ 2, 3, 4 }));

    // A selection of more pages is kept, when the canvas moves
    view->goToPage(9);
    fixture.settle();
    QVERIFY(thumbnails->getSelectedPages() == std::vector<pdf::PDFInteger>({ 2, 3, 4 }));

    // One selected page goes to the canvas (a click, the keyboard); the panel
    // reacts to the signal of the selection model of Qt from the event loop
    QSignalSpy titleSpy(thumbnails, &pdf::PDFAppDocumentPanel::titleChanged);
    thumbnails->getListView()->selectionModel()->setCurrentIndex(thumbnails->getModel()->index(1), QItemSelectionModel::ClearAndSelect);
    QCOMPARE(titleSpy.count(), 0);
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(9));
    fixture.settle();
    QVERIFY(titleSpy.count() >= 1);
    QTRY_COMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(1));
    QVERIFY(view->getSelectedPages() == std::vector<pdf::PDFInteger>({ 1 }));

    // Click on a page by the mouse
    QListView* list = thumbnails->getListView();
    const QModelIndex index = thumbnails->getModel()->index(3);
    list->scrollTo(index);
    fixture.settle();
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualRect(index).center());
    QTRY_COMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(3));

    // Ctrl+click adds a page without moving the canvas
    const QModelIndex other = thumbnails->getModel()->index(5);
    list->scrollTo(other);
    fixture.settle();
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, list->visualRect(other).center());
    QVERIFY(thumbnails->getSelectedPages() == std::vector<pdf::PDFInteger>({ 3, 5 }));
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(3));

    // Sync off: the thumbnails stay
    thumbnails->selectPages({ 0 });
    thumbnails->setSyncEnabled(false);
    QVERIFY(!thumbnails->getSyncButton()->isChecked());
    view->goToPage(10);
    fixture.settle();
    QVERIFY(thumbnails->getSelectedPages() == std::vector<pdf::PDFInteger>({ 0 }) || thumbnails->getSelectedPages() == std::vector<pdf::PDFInteger>({ 10 }));
    thumbnails->getSyncButton()->click();
    QVERIFY(thumbnails->isSyncEnabled());
    QTRY_COMPARE(thumbnails->getSelectedPages(), std::vector<pdf::PDFInteger>({ 10 }));

    // Invalid pages are ignored
    thumbnails->selectPages({ -1, 100 });
    QVERIFY(thumbnails->getSelectedPages().empty());
}

void AppDocumentPanelsTest::thumbnailsSizeSlider()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 4));
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    QVERIFY(thumbnails);
    QSlider* slider = thumbnails->getSizeSlider();
    QVERIFY(slider);
    QCOMPARE(slider->size(), QSize(84, 20));
    QCOMPARE(slider->value(), pdf::PDFAppThumbnailsPanel::DEFAULT_SLOT_WIDTH);
    QCOMPARE(thumbnails->getListView()->getItemSize(), QSize(124, 183));

    const QString key = thumbnails->getModel()->getKey(0);
    slider->setValue(pdf::PDFAppThumbnailsPanel::MAXIMUM_SLOT_WIDTH);
    QCOMPARE(thumbnails->getSlotWidth(), pdf::PDFAppThumbnailsPanel::MAXIMUM_SLOT_WIDTH);
    QVERIFY(thumbnails->getListView()->getItemSize().width() > 124);
    QVERIFY(thumbnails->getModel()->getKey(0) != key);
    fixture.settle();

    // One column for large pictures, two for the default
    const QRect first = thumbnails->getListView()->visualRect(thumbnails->getModel()->index(0));
    const QRect second = thumbnails->getListView()->visualRect(thumbnails->getModel()->index(1));
    QVERIFY(second.top() > first.top());

    thumbnails->setSlotWidth(1);
    QCOMPARE(thumbnails->getSlotWidth(), pdf::PDFAppThumbnailsPanel::MINIMUM_SLOT_WIDTH);
    QCOMPARE(slider->value(), pdf::PDFAppThumbnailsPanel::MINIMUM_SLOT_WIDTH);
    thumbnails->setSlotWidth(100000);
    QCOMPARE(thumbnails->getSlotWidth(), pdf::PDFAppThumbnailsPanel::MAXIMUM_SLOT_WIDTH);
    QTRY_VERIFY_WITH_TIMEOUT(PanelsTestHelper::countVisiblePictures(thumbnails) == PanelsTestHelper::countVisibleRows(thumbnails), 20000);
}

void AppDocumentPanelsTest::thumbnailsContextMenu()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 4));
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    QVERIFY(thumbnails);
    thumbnails->selectPages({ 1, 2 });

    // 266:12848: Rotate Left / Right, Insert Pages…, Move to…, Extract to New Document, Remove Pages (danger)
    QPointer<QMenu> menu = thumbnails->createContextMenu();
    QStringList texts;
    for (QAction* action : menu->actions())
    {
        if (!action->isSeparator())
        {
            texts << action->text();
        }
    }
    QCOMPARE(texts, QStringList({ QStringLiteral("Rotate Left"), QStringLiteral("Rotate Right"), QStringLiteral("Insert Pages…"), QStringLiteral("Move to…"),
                                  QStringLiteral("Extract to New Document"), QStringLiteral("Remove Pages") }));
    QVERIFY(PanelsTestHelper::findAction(menu, QStringLiteral("removePages"))->property("destructive").toBool());
    for (QAction* action : menu->actions())
    {
        QVERIFY(action->isSeparator() || action->isEnabled());
    }

    delete menu;

    // A page tool of the menu opens its route /document/{id}/tool/{toolId} (phase 1 showed Page Not
    // Found): the page of the tool in the tab of the document, the view in the tool mode of its shell,
    // Back returns to the view. Every tool is given the pages of the menu: Extract to New Document and
    // Remove Pages work on exactly them, Insert Pages reads them for Replace (K36), Manage Pages runs
    // over this document (plan 3b, QB1 B, QB7 b)
    const std::vector<pdf::PDFInteger> menuPages({ 1, 2 });
    const std::pair<const char*, const char*> actionTools[] = { { "extractPages", "pages.extract" }, { "insertPages", "pages.insert" },
                                                                { "movePages", "pages.manage" }, { "removePages", "pages.remove" } };
    for (const auto& [actionName, toolIdText] : actionTools)
    {
        const QString toolId = QString::fromLatin1(toolIdText);
        thumbnails->selectPages(menuPages);
        fixture.settle();
        QPointer<QMenu> toolMenu = thumbnails->createContextMenu();
        PanelsTestHelper::findAction(toolMenu, QString::fromLatin1(actionName))->trigger();
        fixture.settle();

        // The view stays shown: the tool runs in it (its tool mode), not in a page instead of it
        QVERIFY(tab->isViewShown());
        QPointer<pdf::PDFAppToolDocumentPage> toolPage = qobject_cast<pdf::PDFAppToolDocumentPage*>(tab->getPage());
        QVERIFY2(toolPage, actionName);
        QCOMPARE(toolPage->getToolId(), toolId);
        QVERIFY(tab->getHistory().getCurrentEntry());
        QCOMPARE(tab->getHistory().getCurrentEntry()->route, pdf::PDFAppRoutes::documentTool(tab->getDocumentId(), toolId));
        pdf::PDFDocumentToolShell* shell = toolPage->getShell();
        QVERIFY2(shell, actionName);
        QCOMPARE(shell->getState(), pdf::PDFDocumentToolShell::State::Editing);
        QVERIFY(tab->getView()->isToolModeActive());
        QVERIFY(shell->getHost());
        QCOMPARE(shell->getHost()->getSelectedPages(), menuPages);
        QCOMPARE(shell->getHost()->getExplicitlySelectedPages(), menuPages);

        pdf::PDFDocumentToolGUI* gui = shell->getGUI();
        if (toolId == QLatin1String("pages.extract") || toolId == QLatin1String("pages.remove"))
        {
            pdf::PDFAppPageMarkingToolGUI* markingGui = qobject_cast<pdf::PDFAppPageMarkingToolGUI*>(gui);
            QVERIFY2(markingGui, actionName);
            QCOMPARE(markingGui->getTargetPages(), menuPages);
            QCOMPARE(bool(qobject_cast<pdf::PDFAppExtractToolGUI*>(gui)), toolId == QLatin1String("pages.extract"));
        }
        else if (toolId == QLatin1String("pages.manage"))
        {
            QVERIFY(qobject_cast<pdf::PDFAppManageToolGUI*>(gui));
            QCOMPARE(shell->getModel()->getValue(QString::fromLatin1(pdf::PDFDocumentToolManage::PARAMETER_OUTPUT)).toString(),
                     QString::fromLatin1(pdf::PDFDocumentToolManage::OUTPUT_DOCUMENT));
        }
        else
        {
            QVERIFY(qobject_cast<pdf::PDFAppInsertToolGUIBase*>(gui));
        }

        QVERIFY(fixture.window->getNavigator()->goBack(tab));
        fixture.settle();
        QTRY_VERIFY(tab->isViewShown());
        QTRY_VERIFY(!toolPage);
        QVERIFY(!qobject_cast<pdf::PDFAppToolDocumentPage*>(tab->getPage()));
        QVERIFY(!tab->getView()->isToolModeActive());
        QCOMPARE(tab->getHistory().getCurrentEntry()->route.getSegments(), QStringList({ QStringLiteral("document"), tab->getDocumentId() }));
        delete toolMenu;
    }

    // The context menu by the keyboard opens at the current page and closes
    thumbnails->getListView()->setFocus();
    QContextMenuEvent event(QContextMenuEvent::Keyboard, QPoint(0, 0), thumbnails->getListView()->mapToGlobal(QPoint(-50, -50)));
    QApplication::sendEvent(thumbnails->getListView(), &event);
    fixture.settle();
    QMenu* shown = thumbnails->findChild<QMenu*>(QStringLiteral("thumbnailsContextMenu"));
    QVERIFY(shown);
    shown->close();
    fixture.settle();

    // A right click on a page outside of the selection selects it alone
    QListView* list = thumbnails->getListView();
    const QModelIndex index = thumbnails->getModel()->index(0);
    thumbnails->selectPages({ 2, 3 });
    list->scrollTo(index);
    fixture.settle();
    QVERIFY2(list->viewport()->rect().contains(list->visualRect(index).center()), "the first page is visible");
    QContextMenuEvent mouseEvent(QContextMenuEvent::Mouse, list->visualRect(index).center(), list->viewport()->mapToGlobal(list->visualRect(index).center()));
    QApplication::sendEvent(list->viewport(), &mouseEvent);
    fixture.settle();
    QVERIFY(thumbnails->getSelectedPages() == std::vector<pdf::PDFInteger>({ 0 }));
    if (QMenu* opened = thumbnails->findChild<QMenu*>(QStringLiteral("thumbnailsContextMenu")))
    {
        opened->close();
    }
    fixture.settle();
}

void AppDocumentPanelsTest::thumbnailsRotateUndoLocked()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 4));
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    pdf::PDFAppDocument* document = tab->getDocument();
    QVERIFY(thumbnails && document);

    thumbnails->selectPages({ 1, 3 });
    const quint64 version = document->getVersion();
    QVERIFY(tab->isCommandEnabled(pdf::PDFAppCommands::rotatePagesRight()));
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::rotatePagesRight()));
    fixture.settle();
    QCOMPARE(document->getVersion(), version + 1);
    const pdf::PDFCatalog* catalog = document->getDocument()->getCatalog();
    QCOMPARE(catalog->getPage(1)->getPageRotation(), pdf::PageRotation::Rotate90);
    QCOMPARE(catalog->getPage(3)->getPageRotation(), pdf::PageRotation::Rotate90);
    QCOMPARE(catalog->getPage(0)->getPageRotation(), pdf::PageRotation::None);

    // The selection of more pages survives the new version
    QVERIFY(thumbnails->getSelectedPages() == std::vector<pdf::PDFInteger>({ 1, 3 }));

    // Left twice from 90 = 270; the menu runs the same command
    QPointer<QMenu> menu = thumbnails->createContextMenu();
    PanelsTestHelper::findAction(menu, QStringLiteral("rotateLeft"))->trigger();
    delete menu;
    menu = thumbnails->createContextMenu();
    PanelsTestHelper::findAction(menu, QStringLiteral("rotateLeft"))->trigger();
    delete menu;
    fixture.settle();
    QCOMPARE(document->getDocument()->getCatalog()->getPage(1)->getPageRotation(), pdf::PageRotation::Rotate270);

    // One undo step each
    QVERIFY(document->getUndoStack()->canUndo());
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::undo()));
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::undo()));
    fixture.settle();
    QCOMPARE(document->getDocument()->getCatalog()->getPage(1)->getPageRotation(), pdf::PageRotation::Rotate90);

    // Locked: refused, the menu items are off
    document->setLocked(true);
    fixture.settle();
    QVERIFY(!tab->isCommandEnabled(pdf::PDFAppCommands::rotatePagesLeft()));
    menu = thumbnails->createContextMenu();
    QVERIFY(!PanelsTestHelper::findAction(menu, QStringLiteral("rotateLeft"))->isEnabled());
    QVERIFY(!PanelsTestHelper::findAction(menu, QStringLiteral("removePages"))->isEnabled());
    QVERIFY(PanelsTestHelper::findAction(menu, QStringLiteral("extractPages"))->isEnabled());
    delete menu;
    pdf::PDFAppDocumentPanelCommandHandler* handler = qobject_cast<pdf::PDFAppDocumentPanelCommandHandler*>(tab->findHandler(pdf::PDFAppCommands::rotatePagesLeft()));
    QVERIFY(handler);
    QVERIFY(!handler->rotatePages({ 0 }, true));
    document->setLocked(false);
    QVERIFY(!handler->rotatePages({ }, true));
    QVERIFY(!handler->rotatePages({ -1, 99 }, true));
    QVERIFY(handler->rotatePages({ 0, 0, 0 }, false));
    QCOMPARE(document->getDocument()->getCatalog()->getPage(0)->getPageRotation(), pdf::PageRotation::Rotate270);
}

void AppDocumentPanelsTest::thumbnailsLargeDocument()
{
    pdftest::AppDocumentFixture fixture;
    QElapsedTimer timer;
    timer.start();
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::large(fixture.folder(), 2000));
    QVERIFY(tab);
    const qint64 openTime = timer.restart();
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    QVERIFY(thumbnails);
    QCOMPARE(thumbnails->getModel()->rowCount(), 2000);
    QTRY_VERIFY_WITH_TIMEOUT(PanelsTestHelper::countVisiblePictures(thumbnails) == PanelsTestHelper::countVisibleRows(thumbnails), 60000);
    const qint64 firstPictures = timer.restart();

    // Scrolling over all pages queues no more than a few compilations
    QScrollBar* scrollBar = thumbnails->getListView()->verticalScrollBar();
    QVERIFY(scrollBar->maximum() > 0);
    for (int step = 0; step <= 100; ++step)
    {
        scrollBar->setValue(scrollBar->maximum() * step / 100);
        QApplication::processEvents();
        QVERIFY(thumbnails->getScheduler()->getPendingCount() <= pdf::PDFAppThumbnailScheduler::MAXIMUM_PENDING_PAGES);
    }
    QVERIFY(thumbnails->getScheduler()->getMaximumPendingCount() <= pdf::PDFAppThumbnailScheduler::MAXIMUM_PENDING_PAGES);
    QTRY_VERIFY_WITH_TIMEOUT(PanelsTestHelper::countVisiblePictures(thumbnails) == PanelsTestHelper::countVisibleRows(thumbnails), 60000);
    const qint64 scrollPictures = timer.elapsed();

    // The pages drawn are only a small part of the document
    QVERIFY(thumbnails->getScheduler()->getDrawnCount() < 400);
    qInfo("2000 pages: open %lld ms, first thumbnails %lld ms, scroll to the end and its thumbnails %lld ms, %d pictures drawn",
          openTime, firstPictures, scrollPictures, thumbnails->getScheduler()->getDrawnCount());

    // The canvas scrolled with a page chosen in the thumbnails and with all pages
    // selected: each step of the canvas (viewChanged) checks the shown pages once,
    // the selection of 2000 pages stays
    pdf::PDFAppDocumentView* view = tab->getView();
    view->goToPage(1000);
    fixture.settle();
    PanelsTestHelper::clickThumbnail(thumbnails, 1001);
    QTRY_VERIFY(view->isPageShown(1001));
    fixture.settle();
    QCOMPARE(thumbnails->getSelectedPages(), std::vector<pdf::PDFInteger>({ 1001 }));
    QCOMPARE(view->getDisplayedPageIndex(), pdf::PDFInteger(1001));
    timer.restart();
    for (int step = 0; step < 5000 && view->isPageShown(1001); ++step)
    {
        view->getProxy()->scrollByPixels(QPoint(0, -2));
    }
    const qint64 chosenScrollTime = timer.elapsed();
    fixture.settle();
    QVERIFY(!view->isPageShown(1001));
    QCOMPARE(thumbnails->getSelectedPages(), std::vector<pdf::PDFInteger>({ view->getCurrentPageIndex() }));
    QCOMPARE(view->getDisplayedPageIndex(), view->getCurrentPageIndex());

    std::vector<pdf::PDFInteger> allPages(2000);
    std::iota(allPages.begin(), allPages.end(), pdf::PDFInteger(0));
    thumbnails->selectPages(allPages);
    fixture.settle();
    timer.restart();
    for (int step = 0; step < 1000; ++step)
    {
        view->getProxy()->scrollByPixels(QPoint(0, -2));
    }
    const qint64 allScrollTime = timer.elapsed();
    fixture.settle();
    QCOMPARE(thumbnails->getSelectedPages().size(), size_t(2000));
    QCOMPARE(view->getDisplayedPageIndex(), view->getCurrentPageIndex());
    qInfo("2000 pages: the canvas scrolled by steps of 2 px - with a chosen page until it has left %lld ms, with all pages selected 1000 steps %lld ms",
          chosenScrollTime, allScrollTime);

    // Closing the tab while compilations wait never blocks
    timer.restart();
    fixture.window->closeTab(tab);
    fixture.settle();
    QVERIFY(timer.elapsed() < 10000);
}

void AppDocumentPanelsTest::thumbnailsRightClickRotate_data()
{
    QTest::addColumn<int>("layout");
    QTest::addColumn<bool>("sync");
    QTest::addColumn<int>("canvasPageIndex");

    // Two pages: the pages 3 and 4 (indices 2, 3) have the same width - the zoom of Fit width of
    // PDFDrawWidgetProxy is computed for its current page, two pages of other widths
    // get another zoom by any update of the layout
    QTest::newRow("continuous") << int(pdf::PDFAppViewLayout::Continuous) << true << 5;
    QTest::newRow("continuous-sync-off") << int(pdf::PDFAppViewLayout::Continuous) << false << 5;
    QTest::newRow("two-columns") << int(pdf::PDFAppViewLayout::TwoColumns) << true << 4;
    QTest::newRow("two-pages") << int(pdf::PDFAppViewLayout::TwoPages) << true << 2;
}

void AppDocumentPanelsTest::thumbnailsRightClickRotate()
{
    // The owner's report: Rotate of the context menu of a thumbnail rotated nothing
    // or another page, the canvas jumped. A right click by the mouse on a page far
    // from the canvas, rotated again at the same position of the mouse.
    QFETCH(int, layout);
    QFETCH(bool, sync);
    QFETCH(int, canvasPageIndex);
    const pdf::PDFInteger canvasPage = canvasPageIndex;

    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(PanelsTestHelper::mixedPages(fixture.folder(), 30));
    QVERIFY(tab);
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentView* view = tab->getView();
    QVERIFY(thumbnails && document && view);

    view->setViewLayout(pdf::PDFAppViewLayout(layout));
    fixture.settle();
    view->goToPage(canvasPage);
    fixture.settle();
    thumbnails->setSyncEnabled(sync);
    QCOMPARE(view->getCurrentPageIndex(), canvasPage);
    const double canvasTop = PanelsTestHelper::pageTop(view, canvasPage);
    QVERIFY(!std::isnan(canvasTop));

    // The list scrolled to page 26 (index 25), the canvas stays at its page
    QListView* list = thumbnails->getListView();
    list->scrollTo(thumbnails->getModel()->index(25), QAbstractItemView::PositionAtCenter);
    fixture.settle();
    const int scrollPosition = list->verticalScrollBar()->value();
    QVERIFY(scrollPosition > 0);
    const QPoint position = list->visualRect(thumbnails->getModel()->index(25)).center();

    const std::vector<pdf::PDFInteger> clickedPage({ 25 });
    const pdf::PageRotation expected[] = { pdf::PageRotation::Rotate90, pdf::PageRotation::Rotate180, pdf::PageRotation::Rotate90 };
    const char* items[] = { "rotateRight", "rotateRight", "rotateLeft" };
    for (int round = 0; round < 3; ++round)
    {
        QCOMPARE(list->indexAt(position).row(), 25);
        QMenu* menu = PanelsTestHelper::rightClickAt(thumbnails, position);
        QVERIFY(menu);

        // The page of the menu is selected, the canvas has not moved
        QCOMPARE(thumbnails->getSelectedPages(), clickedPage);
        QCOMPARE(view->getSelectedPages(), clickedPage);
        QCOMPARE(thumbnails->getContextPages(), clickedPage);
        QCOMPARE(view->getCurrentPageIndex(), canvasPage);
        QCOMPARE(PanelsTestHelper::pageTop(view, canvasPage), canvasTop);

        QVERIFY(PanelsTestHelper::clickMenuItem(menu, QString::fromLatin1(items[round])));
        fixture.settle();

        // Only the clicked page is rotated; the canvas, the list and the selection stay
        QCOMPARE(document->getDocument()->getCatalog()->getPage(25)->getPageRotation(), expected[round]);
        QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::None).size(), size_t(29));
        QCOMPARE(view->getCurrentPageIndex(), canvasPage);
        QVERIFY2(qAbs(PanelsTestHelper::pageTop(view, canvasPage) - canvasTop) <= 1.0, qPrintable(QStringLiteral("%1, before %2").arg(PanelsTestHelper::pageTop(view, canvasPage)).arg(canvasTop)));
        QCOMPARE(list->verticalScrollBar()->value(), scrollPosition);
        QCOMPARE(thumbnails->getSelectedPages(), clickedPage);
        QCOMPARE(view->getSelectedPages(), clickedPage);
        QCOMPARE(fixture.undoCount(document), round + 1);
    }

    // Undo / redo keep the canvas, the list and the selection too
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::undo()));
    fixture.settle();
    QCOMPARE(document->getDocument()->getCatalog()->getPage(25)->getPageRotation(), pdf::PageRotation::Rotate180);
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::redo()));
    fixture.settle();
    QCOMPARE(document->getDocument()->getCatalog()->getPage(25)->getPageRotation(), pdf::PageRotation::Rotate90);
    QCOMPARE(view->getCurrentPageIndex(), canvasPage);
    QVERIFY(qAbs(PanelsTestHelper::pageTop(view, canvasPage) - canvasTop) <= 1.0);
    QCOMPARE(list->verticalScrollBar()->value(), scrollPosition);
    QCOMPARE(thumbnails->getSelectedPages(), clickedPage);

    // A left click still goes to the page
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, position);
    fixture.settle();
    QTRY_COMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(layout == int(pdf::PDFAppViewLayout::Continuous) ? 25 : 24));
}

void AppDocumentPanelsTest::thumbnailsRightClickSelection()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(PanelsTestHelper::mixedPages(fixture.folder(), 30));
    QVERIFY(tab);
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentView* view = tab->getView();
    QVERIFY(thumbnails && document && view);
    view->goToPage(2);
    fixture.settle();

    // A right click on a page of a selection of more pages: the menu acts on all of them
    const std::vector<pdf::PDFInteger> selection({ 10, 11, 12 });
    thumbnails->selectPages(selection);
    fixture.settle();
    QVERIFY(PanelsTestHelper::clickMenuItem(PanelsTestHelper::rightClickThumbnail(thumbnails, 11), QStringLiteral("rotateLeft")));
    fixture.settle();
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate270), selection);
    QCOMPARE(thumbnails->getSelectedPages(), selection);
    QCOMPARE(thumbnails->getSubtitle(), QStringLiteral("3 of 30 pages selected"));
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(2));

    // A right click on a page outside of the selection: that page alone
    QMenu* menu = PanelsTestHelper::rightClickThumbnail(thumbnails, 20);
    QCOMPARE(thumbnails->getSelectedPages(), std::vector<pdf::PDFInteger>({ 20 }));
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(2));
    QVERIFY(PanelsTestHelper::clickMenuItem(menu, QStringLiteral("rotateRight")));
    fixture.settle();
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate90), std::vector<pdf::PDFInteger>({ 20 }));
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate270), selection);

    // Ctrl + the right button on a page outside of the selection: that page alone
    menu = PanelsTestHelper::rightClickThumbnail(thumbnails, 22, Qt::ControlModifier);
    QCOMPARE(thumbnails->getSelectedPages(), std::vector<pdf::PDFInteger>({ 22 }));
    QVERIFY(PanelsTestHelper::clickMenuItem(menu, QStringLiteral("rotateRight")));
    fixture.settle();
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate90), std::vector<pdf::PDFInteger>({ 20, 22 }));
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(2));

    // The canvas moves while the menu is open (the selection follows it): the menu
    // still rotates the page, for which it was opened
    menu = PanelsTestHelper::rightClickThumbnail(thumbnails, 25);
    QVERIFY(menu);
    QCOMPARE(thumbnails->getContextPages(), std::vector<pdf::PDFInteger>({ 25 }));
    view->goToPage(8);
    fixture.settle();
    QCOMPARE(thumbnails->getSelectedPages(), std::vector<pdf::PDFInteger>({ 8 }));
    QVERIFY(menu->isVisible());
    QVERIFY(PanelsTestHelper::clickMenuItem(menu, QStringLiteral("rotateRight")));
    fixture.settle();
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate90), std::vector<pdf::PDFInteger>({ 20, 22, 25 }));
    QCOMPARE(document->getDocument()->getCatalog()->getPage(8)->getPageRotation(), pdf::PageRotation::None);
}

void AppDocumentPanelsTest::thumbnailsMenuDocumentChanged()
{
    // A new version of the document with other pages while the context menu is open
    // (an assistant, another window): the menu rotates the page, for which it was
    // opened, never the page now at its index
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(PanelsTestHelper::mixedPages(fixture.folder(), 30));
    QVERIFY(tab);
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    pdf::PDFAppDocument* document = tab->getDocument();
    QVERIFY(thumbnails && document);

    // The page references of the version, for which the menu is opened
    const pdf::PDFObjectReference page26 = document->getDocument()->getCatalog()->getPage(25)->getPageReference();
    const pdf::PDFObjectReference page29 = document->getDocument()->getCatalog()->getPage(28)->getPageReference();

    // Two pages inserted before page 26 (copies of page 1): page 26 is at index 27 now
    QMenu* menu = PanelsTestHelper::rightClickThumbnail(thumbnails, 25);
    QVERIFY(menu);
    {
        pdf::PDFDocumentBuilder builder(document->getDocument().data());
        std::vector<pdf::PDFObjectReference> pages = builder.getPages();
        const pdf::PDFObject firstPage = builder.getObjectByReference(pages.front());
        pages.insert(pages.begin(), { builder.addObject(firstPage), builder.addObject(firstPage) });
        builder.setPages(pages);
        pdf::PDFDocumentPointer inserted(new pdf::PDFDocument(builder.build()));
        QVERIFY(document->commit(pdf::PDFModifiedDocument(inserted, document->getOptionalContentActivity(), pdf::PDFModifiedDocument::Reset),
                                 QStringLiteral("Insert pages"), document->getVersion(), pdf::PDFAppChangeSource::User));
    }
    fixture.settle();
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(32));
    QCOMPARE(document->getDocument()->getCatalog()->getPage(27)->getPageReference(), page26);
    QVERIFY(menu->isVisible());
    QVERIFY(PanelsTestHelper::clickMenuItem(menu, QStringLiteral("rotateRight")));
    fixture.settle();
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate90), std::vector<pdf::PDFInteger>({ 27 }));
    QCOMPARE(fixture.undoCount(document), 2);

    // The page of the menu removed meanwhile: nothing is rotated (no other page)
    menu = PanelsTestHelper::rightClickThumbnail(thumbnails, 30);
    QVERIFY(menu);
    QCOMPARE(document->getDocument()->getCatalog()->getPage(30)->getPageReference(), page29);
    {
        pdf::PDFDocumentBuilder builder(document->getDocument().data());
        std::vector<pdf::PDFObjectReference> pages = builder.getPages();
        pages.erase(pages.begin() + 30);
        builder.setPages(pages);
        pdf::PDFDocumentPointer removed(new pdf::PDFDocument(builder.build()));
        QVERIFY(document->commit(pdf::PDFModifiedDocument(removed, document->getOptionalContentActivity(), pdf::PDFModifiedDocument::Reset),
                                 QStringLiteral("Remove page"), document->getVersion(), pdf::PDFAppChangeSource::User));
    }
    fixture.settle();
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(31));
    QVERIFY(menu->isVisible());
    QVERIFY(PanelsTestHelper::clickMenuItem(menu, QStringLiteral("rotateLeft")));
    fixture.settle();
    QVERIFY(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate270).empty());
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate90), std::vector<pdf::PDFInteger>({ 27 }));
    QCOMPARE(fixture.undoCount(document), 3);
}

void AppDocumentPanelsTest::thumbnailsRightPageOfRow_data()
{
    QTest::addColumn<int>("layout");
    QTest::addColumn<bool>("firstPageRight");
    QTest::addColumn<bool>("sync");

    QTest::newRow("two-pages") << int(pdf::PDFAppViewLayout::TwoPages) << false << true;
    QTest::newRow("two-pages-sync-off") << int(pdf::PDFAppViewLayout::TwoPages) << false << false;
    QTest::newRow("two-pages-first-page-right") << int(pdf::PDFAppViewLayout::TwoPages) << true << true;
    QTest::newRow("two-columns") << int(pdf::PDFAppViewLayout::TwoColumns) << false << true;
    QTest::newRow("two-columns-sync-off") << int(pdf::PDFAppViewLayout::TwoColumns) << false << false;
    QTest::newRow("two-columns-first-page-right") << int(pdf::PDFAppViewLayout::TwoColumns) << true << true;
    QTest::newRow("continuous") << int(pdf::PDFAppViewLayout::Continuous) << false << true;
    QTest::newRow("continuous-sync-off") << int(pdf::PDFAppViewLayout::Continuous) << false << false;
}

void AppDocumentPanelsTest::thumbnailsRightPageOfRow()
{
    // The owner's report (2026-10-29): with two pages side by side a click on the right
    // page of a row in the thumbnails moved the canvas to the row and the sync with the
    // canvas selected the left page of the row. The selection stays on the clicked page
    // while the page is seen in the canvas, it follows the canvas only when the page has
    // left it; Rotate turns the clicked page. The page field of the toolbar and the
    // page item of the status bar show the clicked page by the same rule (owner
    // 2026-10-29), the current page otherwise.
    QFETCH(int, layout);
    QFETCH(bool, firstPageRight);
    QFETCH(bool, sync);
    const bool isPairs = layout != int(pdf::PDFAppViewLayout::Continuous);
    const bool isBlockMode = layout == int(pdf::PDFAppViewLayout::TwoPages);
    using Pages = std::vector<pdf::PDFInteger>;

    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(PanelsTestHelper::labeledPages(fixture.folder(), 30));
    QVERIFY(tab);
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentView* view = tab->getView();
    QVERIFY(thumbnails && document && view);
    const auto displayed = [](pdf::PDFInteger pageIndex) { return PanelsTestHelper::displayedPage(pageIndex, 30); };

    view->setViewLayout(pdf::PDFAppViewLayout(layout));
    view->setFirstPageRight(firstPageRight);
    fixture.settle();
    view->goToPage(24);
    fixture.settle();
    thumbnails->setSyncEnabled(sync);
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(view->getCurrentPageIndex()));

    // Rows (0, 1), (2, 3), ... or (0), (1, 2), (3, 4), ... with the first page on the right
    const pdf::PDFInteger rightPage = firstPageRight ? 8 : 9;
    const pdf::PDFInteger leftPage = isPairs ? rightPage - 1 : rightPage;
    const Pages clicked({ rightPage });

    // A click on the right page: the canvas goes to its row, the page stays selected
    PanelsTestHelper::clickThumbnail(thumbnails, int(rightPage));
    QTRY_COMPARE(view->getCurrentPageIndex(), leftPage);
    fixture.settle();
    QVERIFY(PanelsTestHelper::isOnCanvas(view, rightPage));
    QCOMPARE(thumbnails->getSelectedPages(), clicked);
    QCOMPARE(view->getSelectedPages(), clicked);
    QCOMPARE(thumbnails->getListView()->currentIndex().row(), int(rightPage));
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(rightPage));

    // The sync turned on (off rows) or on again keeps the page seen in the canvas
    thumbnails->setSyncEnabled(!sync);
    thumbnails->setSyncEnabled(sync);
    fixture.settle();
    QCOMPARE(thumbnails->getSelectedPages(), clicked);
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(rightPage));

    // Rotate of the toolbar (the command of the view) and of the context menu turn the clicked page
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::rotatePagesRight()));
    fixture.settle();
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate90), clicked);
    QCOMPARE(thumbnails->getSelectedPages(), clicked);
    QCOMPARE(view->getSelectedPages(), clicked);
    QVERIFY(PanelsTestHelper::clickMenuItem(PanelsTestHelper::rightClickThumbnail(thumbnails, int(rightPage)), QStringLiteral("rotateRight")));
    fixture.settle();
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::Rotate180), clicked);
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::undo()));
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::undo()));
    fixture.settle();
    QCOMPARE(PanelsTestHelper::rotatedPages(document, pdf::PageRotation::None).size(), size_t(30));
    QCOMPARE(view->getCurrentPageIndex(), leftPage);
    QCOMPARE(thumbnails->getSelectedPages(), clicked);
    QCOMPARE(view->getSelectedPages(), clicked);
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(rightPage));

    // Ctrl adds the other page and removes it again, the canvas stays; more pages
    // selected show the current page
    const pdf::PDFInteger otherPage = rightPage - 1;
    PanelsTestHelper::clickThumbnail(thumbnails, int(otherPage), Qt::ControlModifier);
    QCOMPARE(thumbnails->getSelectedPages(), Pages({ otherPage, rightPage }));
    QCOMPARE(view->getSelectedPages(), Pages({ otherPage, rightPage }));
    QCOMPARE(view->getCurrentPageIndex(), leftPage);
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(leftPage));
    PanelsTestHelper::clickThumbnail(thumbnails, int(otherPage), Qt::ControlModifier);
    QTRY_COMPARE(view->getCurrentPageIndex(), leftPage);
    fixture.settle();
    QCOMPARE(thumbnails->getSelectedPages(), clicked);
    QCOMPARE(view->getSelectedPages(), clicked);
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(rightPage));

    // Shift selects more pages without a move of the canvas, a click on the right page
    // of the next row goes there and keeps that page
    const pdf::PDFInteger nextRight = rightPage + 2;
    const pdf::PDFInteger nextLeft = leftPage + 2;
    PanelsTestHelper::clickThumbnail(thumbnails, int(nextRight), Qt::ShiftModifier);
    QVERIFY(thumbnails->getSelectedPages().size() > 1);
    QCOMPARE(view->getCurrentPageIndex(), leftPage);
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(leftPage));
    PanelsTestHelper::clickThumbnail(thumbnails, int(nextRight));
    QTRY_COMPARE(view->getCurrentPageIndex(), nextLeft);
    fixture.settle();
    QCOMPARE(thumbnails->getSelectedPages(), Pages({ nextRight }));
    QCOMPARE(view->getSelectedPages(), Pages({ nextRight }));
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(nextRight));

    // The canvas scrolled up by steps: the selection stays while the page is seen
    // (also when another page has become the current page), then it follows the
    // canvas (sync on) or stays (sync off)
    if (!isBlockMode)
    {
        bool isCurrentChangedWhileSeen = false;
        bool hasLeft = false;
        for (int step = 0; step < 400 && !hasLeft; ++step)
        {
            view->getProxy()->scrollByPixels(QPoint(0, 20));
            fixture.settle();
            hasLeft = !PanelsTestHelper::isOnCanvas(view, nextRight);
            if (!hasLeft)
            {
                QCOMPARE(thumbnails->getSelectedPages(), Pages({ nextRight }));
                QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(nextRight));
                isCurrentChangedWhileSeen = isCurrentChangedWhileSeen || view->getCurrentPageIndex() != nextLeft;
            }
        }
        QVERIFY(hasLeft);
        QVERIFY(isCurrentChangedWhileSeen);
        const pdf::PDFInteger currentPage = view->getCurrentPageIndex();
        QVERIFY(currentPage >= 0 && currentPage < nextLeft);
        QCOMPARE(thumbnails->getSelectedPages(), sync ? Pages({ currentPage }) : Pages({ nextRight }));
        QCOMPARE(view->getSelectedPages(), sync ? Pages({ currentPage }) : Pages({ nextRight }));
        QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(currentPage));

        // Back to the clicked page by the mouse
        PanelsTestHelper::clickThumbnail(thumbnails, int(nextRight));
        QTRY_COMPARE(view->getCurrentPageIndex(), nextLeft);
        fixture.settle();
        QCOMPARE(thumbnails->getSelectedPages(), Pages({ nextRight }));
        QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(nextRight));
    }

    // A navigation elsewhere: the page has left the canvas
    view->goToPage(24);
    fixture.settle();
    const pdf::PDFInteger currentPage = view->getCurrentPageIndex();
    QVERIFY(currentPage >= 22 && currentPage <= 24);
    QVERIFY(!PanelsTestHelper::isOnCanvas(view, nextRight));
    QCOMPARE(thumbnails->getSelectedPages(), sync ? Pages({ currentPage }) : Pages({ nextRight }));
    QCOMPARE(view->getSelectedPages(), sync ? Pages({ currentPage }) : Pages({ nextRight }));
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(currentPage));

    // The sync turned on while the selected page is not seen selects the current page
    thumbnails->setSyncEnabled(true);
    fixture.settle();
    QCOMPARE(thumbnails->getSelectedPages(), Pages({ currentPage }));
    QCOMPARE(view->getSelectedPages(), Pages({ currentPage }));
    QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(currentPage));

    // Plain scrolling: the selection and the page field follow the current page
    for (int step = 0; step < 40; ++step)
    {
        view->getProxy()->scrollByPixels(QPoint(0, 40));
        fixture.settle();
        QCOMPARE(PanelsTestHelper::displayedPage(view), displayed(view->getCurrentPageIndex()));
        QCOMPARE(thumbnails->getSelectedPages(), Pages({ view->getCurrentPageIndex() }));
    }
    QVERIFY(isBlockMode || view->getCurrentPageIndex() < currentPage);
}

void AppDocumentPanelsTest::rotateKeepsCanvasPage()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(PanelsTestHelper::mixedPages(fixture.folder(), 30));
    QVERIFY(tab);
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentView* view = tab->getView();
    QVERIFY(thumbnails && document && view);
    pdf::PDFAppDocumentPanelCommandHandler* handler = qobject_cast<pdf::PDFAppDocumentPanelCommandHandler*>(tab->findHandler(pdf::PDFAppCommands::rotatePagesRight()));
    QVERIFY(handler);

    // Page 21 scrolled 100 px above the top of the canvas
    view->goToPage(20);
    fixture.settle();
    view->getProxy()->scrollByPixels(QPoint(0, -100));
    fixture.settle();
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(20));
    const double top = PanelsTestHelper::pageTop(view, 20);
    QVERIFY2(top < 0.0, qPrintable(QString::number(top)));
    QListView* list = thumbnails->getListView();
    const int scrollPosition = list->verticalScrollBar()->value();

    // A rotated page above it (portrait 4 and landscape 5 have other heights then),
    // its undo and redo: page 21 stays at its place
    QVERIFY(handler->rotatePages({ 3, 4 }, true));
    fixture.settle();
    QCOMPARE(document->getDocument()->getCatalog()->getPage(4)->getPageRotation(), pdf::PageRotation::Rotate90);
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(20));
    QVERIFY2(qAbs(PanelsTestHelper::pageTop(view, 20) - top) <= 1.0, qPrintable(QString::number(PanelsTestHelper::pageTop(view, 20))));
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::undo()));
    fixture.settle();
    QCOMPARE(document->getDocument()->getCatalog()->getPage(4)->getPageRotation(), pdf::PageRotation::None);
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(20));
    QVERIFY(qAbs(PanelsTestHelper::pageTop(view, 20) - top) <= 1.0);
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::redo()));
    fixture.settle();
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(20));
    QVERIFY(qAbs(PanelsTestHelper::pageTop(view, 20) - top) <= 1.0);
    QCOMPARE(thumbnails->getSelectedPages(), std::vector<pdf::PDFInteger>({ 20 }));
    QCOMPARE(list->verticalScrollBar()->value(), scrollPosition);

    // The shown page itself (the command of the canvas without a selection): the same
    // part of the page stays at the top of the canvas
    const pdf::PDFWidgetSnapshot before = view->getProxy()->getSnapshot();
    const double heightBefore = before.getPageSnapshot(20)->rect.height();
    const double fractionBefore = -top / heightBefore;
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::rotatePagesRight()));
    fixture.settle();
    QCOMPARE(document->getDocument()->getCatalog()->getPage(20)->getPageRotation(), pdf::PageRotation::Rotate90);
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(20));
    const pdf::PDFWidgetSnapshot after = view->getProxy()->getSnapshot();
    const pdf::PDFWidgetSnapshot::SnapshotItem* item = after.getPageSnapshot(20);
    QVERIFY(item);
    QVERIFY2(qAbs(item->rect.height() - heightBefore) > 10.0, "the rotated page has another height");
    QVERIFY2(qAbs(-item->rect.top() / item->rect.height() - fractionBefore) * item->rect.height() <= 1.0,
             qPrintable(QStringLiteral("top %1 height %2, before %3 of %4").arg(item->rect.top()).arg(item->rect.height()).arg(top).arg(heightBefore)));
    QCOMPARE(thumbnails->getSelectedPages(), std::vector<pdf::PDFInteger>({ 20 }));
}

void AppDocumentPanelsTest::outline()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::outline(fixture.folder()));
    pdf::PDFAppOutlinePanel* outline = PanelsTestHelper::panel<pdf::PDFAppOutlinePanel>(tab, QStringLiteral("outline"));
    QVERIFY(outline);
    QCOMPARE(outline->getItemCount(), 4);
    QCOMPARE(outline->getSubtitle(), QStringLiteral("4 items"));
    QCOMPARE(outline->getTreeView()->getRowStyle(), pdf::PDFTreeView::RowStyle::Outline);

    QAbstractItemModel* model = outline->getViewModel();
    QCOMPARE(model->rowCount(), 3);
    QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Introduction"));
    const QModelIndex chapter = model->index(1, 0);
    QCOMPARE(model->rowCount(chapter), 1);
    const QModelIndex section = model->index(0, 0, chapter);
    QCOMPARE(section.data().toString(), QStringLiteral("Section 1.1"));
    QCOMPARE(section.data(pdf::PDFAppOutlinePanel::PageRole).toLongLong(), 2);

    // A click goes to the page
    outline->activateItem(section);
    fixture.settle();
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));

    // The item of the current page is selected (the greatest page not after it)
    tab->getView()->goToPage(3);
    fixture.settle();
    QTRY_COMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("Section 1.1"));
    tab->getView()->goToPage(4);
    fixture.settle();
    QTRY_COMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("Appendix"));

    // Search outline…
    outline->getSearchField()->setText(QStringLiteral("section"));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Chapter 1"));
    outline->getSearchField()->setText(QStringLiteral("nothing at all"));
    QCOMPARE(model->rowCount(), 0);
    outline->getSearchField()->clear();
    QCOMPARE(model->rowCount(), 3);

    // Invalid indices are ignored
    outline->activateItem(QModelIndex());
    QStandardItemModel other;
    other.appendRow(new QStandardItem(QStringLiteral("x")));
    outline->activateItem(other.index(0, 0));
}

void AppDocumentPanelsTest::outlineHostile()
{
    pdftest::AppDocumentFixture fixture;
    const QString path = PanelsTestHelper::hostileOutline(fixture.folder());
    QVERIFY(!path.isEmpty());
    pdf::PDFAppDocumentTab* tab = fixture.open(path);
    QVERIFY(tab);
    pdf::PDFAppOutlinePanel* outline = PanelsTestHelper::panel<pdf::PDFAppOutlinePanel>(tab, QStringLiteral("outline"));
    QVERIFY(outline);
    QVERIFY(outline->getItemCount() > 0);

    // Control characters are spaces, an item without a page shows a message
    const QModelIndex first = outline->getViewModel()->index(0, 0);
    QVERIFY(!first.data().toString().contains(QChar(1)));
    QVERIFY(!first.data().toString().contains(QChar(u'\n')));
    const QModelIndex second = outline->getViewModel()->index(0, 0, first);
    if (second.isValid())
    {
        QCOMPARE(second.data(pdf::PDFAppOutlinePanel::PageRole).toLongLong(), -1);
        outline->activateItem(second);
    }
    outline->getSearchField()->setText(QStringLiteral("Level 2"));
    outline->getSearchField()->setText(QString(2000, QChar(u'x')));
    outline->getSearchField()->clear();
}

void AppDocumentPanelsTest::layers()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::layers(fixture.folder()));
    pdf::PDFAppLayersPanel* layers = PanelsTestHelper::panel<pdf::PDFAppLayersPanel>(tab, QStringLiteral("layers"));
    QVERIFY(layers);
    QCOMPARE(layers->getLayerCount(), 2);
    QCOMPARE(layers->getSubtitle(), QStringLiteral("2 layers"));

    pdf::PDFAppLayersModel* model = layers->getModel();
    QCOMPARE(model->rowCount(QModelIndex()), 2);
    const QModelIndex layerA = model->index(0, 0, QModelIndex());
    const QModelIndex layerB = model->index(1, 0, QModelIndex());
    QCOMPARE(layerA.data().toString(), QStringLiteral("Layer A"));
    QCOMPARE(layerA.data(Qt::CheckStateRole).toInt(), int(Qt::Checked));
    QCOMPARE(layerB.data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
    QCOMPARE(layerB.data(Qt::ToolTipRole).toString(), QStringLiteral("Layer B"));

    // A switch changes the activity of the document (the view), not the document
    const quint64 version = tab->getDocument()->getVersion();
    QSignalSpy spy(model, &QAbstractItemModel::dataChanged);
    QVERIFY(model->setData(layerB, Qt::Checked, Qt::CheckStateRole));
    QCOMPARE(layerB.data(Qt::CheckStateRole).toInt(), int(Qt::Checked));
    QVERIFY(spy.count() > 0);
    QCOMPARE(tab->getDocument()->getVersion(), version);

    // The activity changed elsewhere repaints the rows
    spy.clear();
    pdf::PDFOptionalContentActivity* activity = tab->getDocument()->getOptionalContentActivity();
    const auto ocgs = tab->getDocument()->getDocument()->getCatalog()->getOptionalContentProperties()->getAllOptionalContentGroups();
    activity->setState(ocgs.front(), pdf::OCState::OFF);
    QVERIFY(spy.count() > 0);
    QCOMPARE(layerA.data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
}

void AppDocumentPanelsTest::thumbnailsLayersAfterResetToSameDocument()
{
    // The pictures of the thumbnails show the layers as the view (a layer switched off is not
    // drawn). A change with the flag Reset, which keeps the same document (an assistant, a
    // user change of the tool runs, UnitTestsAppMcp catalogRerunsOnNewVersions), keeps the
    // activity of the layers: the view and the thumbnails never read a deleted one
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::layers(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    QVERIFY(thumbnails);

    // Layer A: the blue square 10 10 50 50 of the page 300 x 400 (layers.pdf; its content
    // follows the stream of the text, whose matrix turns the y axis down)
    const auto pictureColor = [thumbnails]() -> QColor
    {
        const QImage image = thumbnails->getModel()->index(0).data(pdf::PDFComponentRoles::PixmapRole).value<QPixmap>().toImage();
        if (image.isNull())
        {
            return QColor();
        }
        const double scale = double(image.height()) / 400.0;
        return image.pixelColor(int(35.0 * scale), int(35.0 * scale));
    };
    QTRY_VERIFY2_WITH_TIMEOUT(pictureColor() == QColor(0, 0, 255), qPrintable(pictureColor().name()), 20000);

    // The layer switched off in the view: the picture is drawn again without it
    pdf::PDFOptionalContentActivity* activity = document->getOptionalContentActivity();
    const std::vector<pdf::PDFObjectReference> groups = document->getDocument()->getCatalog()->getOptionalContentProperties()->getAllOptionalContentGroups();
    QCOMPARE(groups.size(), size_t(2));
    activity->setState(groups.front(), pdf::OCState::OFF);
    QTRY_VERIFY_WITH_TIMEOUT(pictureColor() == QColor(255, 255, 255), 20000);

    // A reset to the same document: the activity stays (also for the view), the layer stays off
    const quint64 version = document->getVersion();
    QVERIFY(document->commit(pdf::PDFModifiedDocument(document->getDocument(), document->getOptionalContentActivity(), pdf::PDFModifiedDocument::Reset),
                             QStringLiteral("Change"), version, pdf::PDFAppChangeSource::User));
    fixture.settle();
    QCOMPARE(document->getVersion(), version + 1);
    QCOMPARE(document->getOptionalContentActivity(), activity);
    QCOMPARE(tab->getView()->getProxy()->getOptionalContentActivity(), document->getOptionalContentActivity());
    QCOMPARE(activity->getState(groups.front()), pdf::OCState::OFF);
    QTRY_VERIFY_WITH_TIMEOUT(PanelsTestHelper::countVisiblePictures(thumbnails) == PanelsTestHelper::countVisibleRows(thumbnails), 20000);
    QCOMPARE(pictureColor(), QColor(255, 255, 255));
}

void AppDocumentPanelsTest::layersKeptOverReset()
{
    // A change, which replaces the activity of the optional content (Rotate is a
    // Reset change, undo / redo of it too), keeps the layers switched by the user
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::layers(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    const auto ocgs = document->getDocument()->getCatalog()->getOptionalContentProperties()->getAllOptionalContentGroups();
    QCOMPARE(ocgs.size(), size_t(2));
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[0]), pdf::OCState::ON);
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[1]), pdf::OCState::OFF);

    // The user hides layer A and shows layer B
    document->getOptionalContentActivity()->setState(ocgs[0], pdf::OCState::OFF);
    document->getOptionalContentActivity()->setState(ocgs[1], pdf::OCState::ON);

    QPointer<pdf::PDFOptionalContentActivity> oldActivity = document->getOptionalContentActivity();
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::rotatePagesRight()));
    fixture.settle();
    QVERIFY(document->getOptionalContentActivity() != oldActivity.data());
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[0]), pdf::OCState::OFF);
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[1]), pdf::OCState::ON);

    // The view and the layers panel have the new activity with the states
    pdf::PDFAppLayersPanel* layers = PanelsTestHelper::panel<pdf::PDFAppLayersPanel>(tab, QStringLiteral("layers"));
    QVERIFY(layers);
    QCOMPARE(layers->getModel()->index(0, 0, QModelIndex()).data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
    QCOMPARE(layers->getModel()->index(1, 0, QModelIndex()).data(Qt::CheckStateRole).toInt(), int(Qt::Checked));

    // Undo and redo
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::undo()));
    fixture.settle();
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[0]), pdf::OCState::OFF);
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[1]), pdf::OCState::ON);
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::redo()));
    fixture.settle();
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[0]), pdf::OCState::OFF);
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[1]), pdf::OCState::ON);

    // A new version with other defaults of the layers (a file changed by another
    // program and reloaded): only the layer switched by the user keeps its state,
    // the other one takes the default of the new version (B is shown by default now)
    document->getOptionalContentActivity()->setState(ocgs[1], pdf::OCState::OFF);
    {
        pdf::PDFDocumentBuilder builder(document->getDocument().data());
        pdf::PDFArrayBuilder groups;
        groups.appendItem(pdf::PDFObject::createReference(ocgs[0]));
        groups.appendItem(pdf::PDFObject::createReference(ocgs[1]));
        pdf::PDFArrayBuilder order;
        order.appendItem(pdf::PDFObject::createReference(ocgs[0]));
        order.appendItem(pdf::PDFObject::createReference(ocgs[1]));
        pdf::PDFDictionaryBuilder defaultConfiguration;
        defaultConfiguration.setEntry(pdf::PDFInplaceOrMemoryString("Order"), pdf::PDFObject::createArray(std::move(order)));
        pdf::PDFDictionaryBuilder properties;
        properties.setEntry(pdf::PDFInplaceOrMemoryString("OCGs"), pdf::PDFObject::createArray(std::move(groups)));
        properties.setEntry(pdf::PDFInplaceOrMemoryString("D"), pdf::PDFObject::createDictionary(std::move(defaultConfiguration)));
        builder.setCatalogOptionalContentProperties(builder.addObject(pdf::PDFObject::createDictionary(std::move(properties))));
        const pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(builder.build()));
        QCOMPARE(pdf::PDFOptionalContentActivity(pointer.data(), pdf::OCUsage::View, nullptr).getState(ocgs[1]), pdf::OCState::ON);
        const pdf::PDFModifiedDocument modified(pointer, document->getOptionalContentActivity(), pdf::PDFModifiedDocument::Reset);
        QVERIFY(document->commit(modified, QStringLiteral("Other defaults"), document->getVersion(), pdf::PDFAppChangeSource::User));
    }
    fixture.settle();
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[0]), pdf::OCState::OFF);
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[1]), pdf::OCState::ON);

    // A document without the layers of the old one: nothing is copied (no crash)
    QVERIFY(PanelsTestHelper::replaceDocument(tab, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("no-layers.pdf"), 1)));
    fixture.settle();
    QCOMPARE(document->getOptionalContentActivity()->getState(ocgs[0]), pdf::OCState::Unknown);
}

void AppDocumentPanelsTest::outlineSamePage()
{
    // Owner report: an item of a page with another item earlier on it - the clicked
    // item stays selected, when the view reaches its page (also with three items
    // of a page); the sync by the canvas runs, when the view reaches another page,
    // and takes the item closest above the top of the view
    using Position = pdf::PDFAppOutlinePanel::ItemPosition;
    constexpr double pageTop = std::numeric_limits<double>::infinity();
    const std::vector<Position> positions = { { 0, 390.0 }, { 0, 150.0 }, { 1, 380.0 }, { 1, 200.0 }, { 1, 50.0 }, { 2, pageTop }, { -1, pageTop } };
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, 1, pageTop), 2);  // top of the page not reached: the topmost
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, 1, 400.0), 2);
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, 1, 380.0), 2);
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, 1, 250.0), 2);
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, 1, 199.0), 3);
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, 1, 10.0), 4);
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, 0, 100.0), 1);
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, 2, 0.0), 5);    // Fit: the top of the page
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, 7, 0.0), 5);    // a page without items: the last page with one
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex({ { 3, pageTop }, { 3, pageTop } }, 3, pageTop), 1); // equal: the later
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex({ { 3, 100.0 }, { 3, 300.0 } }, 5, 0.0), 0);         // an earlier page: its lowest
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex(positions, -1, 0.0), -1);
    QCOMPARE(pdf::PDFAppOutlinePanel::findCurrentItemIndex({ }, 1, 0.0), -1);

    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(PanelsTestHelper::sharedPageOutline(fixture.folder(), false));
    pdf::PDFAppOutlinePanel* outline = PanelsTestHelper::panel<pdf::PDFAppOutlinePanel>(tab, QStringLiteral("outline"));
    QVERIFY(outline);
    fixture.settle();
    QAbstractItemModel* model = outline->getViewModel();
    QCOMPARE(model->rowCount(), 6);
    pdf::PDFTreeView* tree = outline->getTreeView();
    pdf::PDFAppDocumentView* view = tab->getView();

    // A click on each item of a page with two and with three items: the clicked one stays
    for (const int row : { 3, 2, 4, 3, 1, 0, 1 })
    {
        const QModelIndex index = model->index(row, 0);
        const QString title = index.data().toString();
        tree->scrollTo(index);
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, tree->visualRect(index).center());
        fixture.settle();
        QTRY_COMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(row < 2 ? 0 : 1));
        QTest::qWait(50);
        fixture.settle();
        QCOMPARE(outline->getCurrentItem().data().toString(), title);
    }

    // Another page and back by the view (the top of the page): the topmost item
    view->goToPage(2);
    fixture.settle();
    QTRY_COMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("Chapter of page 3"));
    view->goToPage(1);
    fixture.settle();
    QTRY_COMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(1));
    QTRY_COMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("First of page 2"));

    // Scrolled down inside of page 2: the item selected by the view (not activated by
    // the user) follows the view - the second item, when its top is passed (the
    // selection is updated by a change of the filter here, as by a change of the page)
    for (int step = 0; step < 400 && view->getCurrentPageIndex() == 1 && PanelsTestHelper::viewTop(view, 1) > 190.0; ++step)
    {
        view->getProxy()->scrollByPixels(QPoint(0, -5));
        fixture.settle();
    }
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(1));
    QVERIFY(PanelsTestHelper::viewTop(view, 1) <= 190.0);
    outline->getSearchField()->setText(QStringLiteral("page"));
    fixture.settle();
    QCOMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("Second of page 2"));
    outline->getSearchField()->clear();
    fixture.settle();
    QCOMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("Second of page 2"));

    // The first item activated by the user stays selected on its page (also after
    // the filter has changed)
    {
        const QModelIndex first = model->index(2, 0);
        QCOMPARE(first.data().toString(), QStringLiteral("First of page 2"));
        tree->scrollTo(first);
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, tree->visualRect(first).center());
        fixture.settle();
        QCOMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("First of page 2"));
        outline->getSearchField()->setText(QStringLiteral("page"));
        fixture.settle();
        QCOMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("First of page 2"));
        outline->getSearchField()->clear();
        fixture.settle();
    }

    // Scrolled up from page 3 into the bottom of page 2: the item closest above the
    // top of the view (the third one, its destination is above it)
    view->goToPage(2);
    fixture.settle();
    QTRY_COMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("Chapter of page 3"));
    for (int step = 0; step < 400 && view->getCurrentPageIndex() != 1; ++step)
    {
        view->getProxy()->scrollByPixels(QPoint(0, 5));
        fixture.settle();
    }
    QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(1));
    fixture.settle();
    const double top = PanelsTestHelper::viewTop(view, 1);
    const std::vector<Position> documentPositions = { { 0, 390.0 }, { 0, 150.0 }, { 1, 380.0 }, { 1, 200.0 }, { 1, 50.0 }, { 2, pageTop } };
    const int expected = pdf::PDFAppOutlinePanel::findCurrentItemIndex(documentPositions, 1, top);
    QVERIFY(expected >= 2 && expected <= 4);
    QTRY_COMPARE(outline->getCurrentItem().data().toString(), model->index(expected, 0).data().toString());
    if (top < 50.0)
    {
        QCOMPARE(outline->getCurrentItem().data().toString(), QStringLiteral("Third of page 2"));
    }
}

void AppDocumentPanelsTest::annotationListsShared()
{
    // The attachments and the notes of a version are collected once and shared by
    // the tabs of the sidebar and the panels (also after a change)
    pdftest::AppDocumentFixture fixture;

    // The tabs of the sidebar do not collect the lists (they are asked at every
    // change of the document): only a shown panel collects its list
    {
        const int attachmentsHidden = pdf::PDFAppAttachments::getCollectCount();
        const int notesHidden = pdf::PDFAppNotes::getCollectCount();
        const QString hiddenPath = fixture.path(QStringLiteral("attachments-hidden.pdf"));
        QVERIFY(QFile::copy(pdftest::AppDocumentSamples::attachments(fixture.folder()), hiddenPath));
        pdf::PDFAppDocumentTab* hiddenTab = fixture.open(hiddenPath);
        QVERIFY(hiddenTab);
        fixture.settle();
        pdf::PDFAppDocumentSidebar* sidebar = hiddenTab->getView()->getSidebar();
        QVERIFY(sidebar->isTabVisible(QStringLiteral("attachments")));
        QVERIFY(sidebar->isTabVisible(QStringLiteral("notes")));
        QVERIFY(hiddenTab->executeCommand(pdf::PDFAppCommands::rotatePagesRight()));
        fixture.settle();
        QVERIFY(sidebar->isTabVisible(QStringLiteral("attachments")));
        QVERIFY(sidebar->isTabVisible(QStringLiteral("notes")));
        QCOMPARE(pdf::PDFAppAttachments::getCollectCount(), attachmentsHidden);
        QCOMPARE(pdf::PDFAppNotes::getCollectCount(), notesHidden);
    }

    const int attachmentsBefore = pdf::PDFAppAttachments::getCollectCount();
    const int notesBefore = pdf::PDFAppNotes::getCollectCount();
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
    QVERIFY(tab);
    QVERIFY(PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments")));
    QVERIFY(PanelsTestHelper::panel<pdf::PDFAppNotesPanel>(tab, QStringLiteral("notes")));
    fixture.settle();
    QCOMPARE(pdf::PDFAppAttachments::getCollectCount() - attachmentsBefore, 1);
    QCOMPARE(pdf::PDFAppNotes::getCollectCount() - notesBefore, 1);
    const std::shared_ptr<const std::vector<pdf::PDFAppAttachment>> list = pdf::PDFAppAttachments::getAttachments(tab->getDocument());
    QCOMPARE(list.get(), pdf::PDFAppAttachments::getAttachments(tab->getDocument()).get());
    QCOMPARE(list->size(), size_t(3));

    // A change (Rotate, a Reset change): once more each
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::rotatePagesRight()));
    fixture.settle();
    QCOMPARE(pdf::PDFAppAttachments::getCollectCount() - attachmentsBefore, 2);
    QCOMPARE(pdf::PDFAppNotes::getCollectCount() - notesBefore, 2);
    QVERIFY(list.get() != pdf::PDFAppAttachments::getAttachments(tab->getDocument()).get());

    // No document: an empty list, nothing stored
    QVERIFY(pdf::PDFAppAttachments::getAttachments(nullptr)->empty());
    QVERIFY(pdf::PDFAppNotes::getNotes(nullptr)->empty());
    pdf::PDFAppDocument loading(fixture.context.get(), nullptr);
    QVERIFY(pdf::PDFAppNotes::getNotes(&loading)->empty());
    QVERIFY(!loading.getDerivedData(QStringLiteral("notes")));
}

void AppDocumentPanelsTest::listGeometry()
{
    // The lists of the sidebar (195:2070 attachments, 195:3910 notes, 195:3445
    // bookmarks): rows 275 wide at x 12 of the sidebar, 2 px between two rows
    // (QListView::setSpacing puts its spacing on both rows - not 4 px)
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
    pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);
    fixture.settle();

    pdf::PDFAppDocumentSidebar* bar = PanelsTestHelper::sidebar(tab);
    auto checkRows = [&bar](QListView* list, int firstRow)
    {
        QVERIFY(list);
        const QRect first = list->visualRect(list->model()->index(firstRow, 0));
        const QRect second = list->visualRect(list->model()->index(firstRow + 1, 0));
        QCOMPARE(second.top() - first.bottom() - 1, 2);
        QCOMPARE(list->viewport()->mapTo(bar, first.topLeft()).x(), 12);
        QCOMPARE(first.width(), bar->width() - 1 - 24);
    };
    checkRows(attachments->getListView(), 0);

    const QString notesPath = PanelsTestHelper::notes(fixture.folder());
    QVERIFY(!notesPath.isEmpty());
    pdf::PDFAppDocumentTab* notesTab = fixture.open(notesPath);
    pdf::PDFAppNotesPanel* notes = PanelsTestHelper::panel<pdf::PDFAppNotesPanel>(notesTab, QStringLiteral("notes"));
    QVERIFY(notes);
    fixture.settle();
    bar = PanelsTestHelper::sidebar(notesTab);
    checkRows(notes->getListView(), 1);
}

void AppDocumentPanelsTest::attachmentsList()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
    pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);
    pdf::PDFAppAttachmentsModel* model = attachments->getModel();
    QCOMPARE(model->rowCount(), 3);
    QCOMPARE(attachments->getSubtitle(), QStringLiteral("3 files"));
    QCOMPARE(model->index(0).data().toString(), QStringLiteral("data.csv"));
    QCOMPARE(model->index(1).data().toString(), QStringLiteral("notes.txt"));
    QCOMPARE(model->getAttachment(2)->page, pdf::PDFInteger(0));
    QVERIFY(model->index(1).data(pdf::PDFComponentRoles::SubtitleRole).toString().startsWith(QStringLiteral("Text file")));
    QCOMPARE(model->index(1).data(pdf::PDFComponentRoles::IconNameRole).toString(), QStringLiteral("file-text"));
    QVERIFY(!model->getAttachment(-1));
    QVERIFY(!model->getAttachment(3));

    // The delegate: the save action in the row, Open in the context menu of a PDF only (O18)
    pdf::PDFAppAttachmentDelegate delegate(nullptr);
    QStyleOptionViewItem option;
    option.rect = QRect(0, 0, 276, 48);
    const QList<pdf::PDFRowDelegate::Action> actions = delegate.getActions(option, model->index(0));
    QCOMPARE(actions.size(), 1);
    QCOMPARE(actions[0].id, int(pdf::PDFAttachmentDelegate::SaveAction));

    // Kinds and sizes
    QString kind;
    QString icon;
    pdf::PDFAppAttachments::getKind(QStringLiteral("photo.JPG"), &kind, &icon);
    QCOMPARE(kind, QStringLiteral("Image"));
    QCOMPARE(icon, QStringLiteral("image"));
    pdf::PDFAppAttachments::getKind(QStringLiteral("budget.xlsx"), &kind, &icon);
    QCOMPARE(kind, QStringLiteral("Spreadsheet"));
    pdf::PDFAppAttachments::getKind(QStringLiteral("noextension"), &kind, &icon);
    QCOMPARE(kind, QStringLiteral("File"));
    QVERIFY(pdf::PDFAppAttachments::formatSize(-1).isEmpty());
    QVERIFY(!pdf::PDFAppAttachments::formatSize(84000).isEmpty());
    QVERIFY(!pdf::PDFAppAttachments::formatSize(1200000).isEmpty());
    {
        // "kind · size" in the language of the user interface also on a Czech
        // system (O17)
        pdftest::AppSystemLocaleGuard guard(pdftest::AppSystemLocaleGuard::czech());
        QCOMPARE(pdf::PDFAppAttachments::formatSize(84000), QStringLiteral("84 kB"));
        QCOMPARE(pdf::PDFAppAttachments::formatSize(1234567), QStringLiteral("1.2 MB"));
    }
    QVERIFY(pdf::PDFAppAttachments::collect(nullptr).empty());
}

void AppDocumentPanelsTest::attachmentsSave()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
    pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);

    const QString target = fixture.path(QStringLiteral("saved.txt"));
    QString proposed;
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString& file, const QString&) { proposed = file; return target; });
    attachments->saveAttachment(1);
    QTRY_COMPARE(attachments->getRunningCount(), 0);
    QVERIFY(proposed.endsWith(QStringLiteral("notes.txt")));
    QFile file(target);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("Notes of the sample\n"));
    file.close();

    // The save action of the delegate saves too; a canceled dialog writes nothing. A0: the answer of the dialog comes
    // from the event loop - the save runs (waits for its file) after the call
    pdf::PDFAppPanelFileDialogs::setSaveHandler([](QWidget*, const QString&, const QString&, const QString&) { return QString(); });
    attachments->saveAttachment(0);
    QCOMPARE(attachments->getRunningCount(), 1);
    fixture.settle();
    QCOMPARE(attachments->getRunningCount(), 0);

    // A folder, which cannot be written: an error box
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString&, const QString&) { return fixture.path(QStringLiteral("missing/folder/file.txt")); });
    attachments->saveAttachment(0);
    QTRY_VERIFY(PanelsTestHelper::findMessageBox(QStringLiteral("attachmentErrorBox")));
    fixture.closeMessageBoxes();
    attachments->saveAttachment(-1);
    attachments->saveAttachment(100);
}

void AppDocumentPanelsTest::attachmentsSaveFileDialog()
{
    // A0: Save of an attachment shows the file dialog of the system without a nested event loop (a child of the
    // window, modal); the attachment chosen before the dialog is written, when the file comes. Two saves wait at
    // once, each for its own file.
    pdftest::AppDocumentFixture fixture;
    PanelsTestHelper::restoreHandlers();
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
    QPointer<pdf::PDFAppAttachmentsPanel> attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);

    pdftest::NestedEventLoopGuard loopGuard;
    attachments->saveAttachment(1);
    pdf::PDFAppFileDialogRequest* request = pdftest::AppAsyncDialogs::findFileRequest();
    QVERIFY(request);
    QCOMPARE(request->getSettings().title, QStringLiteral("Save Attachment"));
    QCOMPARE(QFileInfo(request->getSettings().path).fileName(), QStringLiteral("notes.txt"));
    QVERIFY(request->getDialog() && request->getDialog()->isVisible());
    QCOMPARE(request->getDialog()->parentWidget(), static_cast<QWidget*>(tab->window()));
    QCOMPARE(attachments->getRunningCount(), 1);
    fixture.settle();
    QCOMPARE(attachments->getRunningCount(), 1);

    const QString target = fixture.path(QStringLiteral("notes by the dialog.txt"));
    QVERIFY(pdftest::AppAsyncDialogs::answerFile(target));
    QTRY_COMPARE(attachments->getRunningCount(), 0);
    QCOMPARE(PanelsTestHelper::readFile(target), QByteArray("Notes of the sample\n"));

    // Two requests: each answer writes its own attachment
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString& proposed, const QString&)
    {
        return fixture.path(QStringLiteral("two-") + QFileInfo(proposed).fileName());
    });
    attachments->saveAttachment(0);
    attachments->saveAttachment(1);
    QCOMPARE(attachments->getRunningCount(), 2);
    QTRY_COMPARE(attachments->getRunningCount(), 0);
    QCOMPARE(PanelsTestHelper::readFile(fixture.path(QStringLiteral("two-notes.txt"))), QByteArray("Notes of the sample\n"));
    QCOMPARE(PanelsTestHelper::readFile(fixture.path(QStringLiteral("two-") + attachments->getModel()->getAttachment(0)->name)).isEmpty(), false);
    PanelsTestHelper::restoreHandlers();

    // The panel deleted while the dialog is open: its answer is dropped, nothing is written; the dialog of the system
    // stays until the user closes it
    attachments->saveAttachment(1);
    QPointer<QFileDialog> dialog = pdftest::AppAsyncDialogs::findFileRequest() ? pdftest::AppAsyncDialogs::findFileRequest()->getDialog() : nullptr;
    QVERIFY(dialog);
    delete attachments.data();
    fixture.settle();
    QVERIFY(!pdftest::AppAsyncDialogs::findFileRequest());
    QVERIFY(dialog && dialog->isVisible());
    const QString late = fixture.path(QStringLiteral("late notes.txt"));
    dialog->selectFile(late);
    static_cast<QDialog*>(dialog.data())->accept();
    fixture.settle();
    QThreadPool::globalInstance()->waitForDone(10000);
    fixture.settle();
    QVERIFY(!dialog || !dialog->isVisible());
    QVERIFY(!QFile::exists(late));
}

void AppDocumentPanelsTest::attachmentsOpen()
{
    // O18: a PDF attachment opens in a new tab directly from the memory (no
    // temporary file, a copy without a file, not in Recent); another file is only
    // saved - a click on its row saves it
    pdftest::AppDocumentFixture fixture;
    const QByteArray inner = PanelsTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("inner-source.pdf"), 3));
    QVERIFY(!inner.isEmpty());
    const QString path = PanelsTestHelper::attachmentFiles(fixture.folder(), QStringLiteral("open.pdf"), { { QStringLiteral("readme.txt"), QByteArray("data of readme.txt") },
                                                                                                         { QStringLiteral("inner.pdf"), inner } });
    QVERIFY(!path.isEmpty());
    pdf::PDFAppDocumentTab* tab = fixture.open(path);
    pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);
    const qsizetype recentCount = fixture.context->getRecent().getFiles().size();
    const int tabCount = fixture.window->getDocumentTabs().size();

    // The context menu offers Open only for the PDF
    pdf::PDFAppAttachmentDelegate delegate(nullptr);
    QStyleOptionViewItem option;
    option.rect = QRect(0, 0, 276, 48);
    QCOMPARE(delegate.getActions(option, attachments->getModel()->index(0)).size(), 2);
    QCOMPARE(delegate.getActions(option, attachments->getModel()->index(1)).size(), 1);

    // Another file: never opened, a click saves it
    QVERIFY(!attachments->openAttachment(1));
    QCOMPARE(attachments->getRunningCount(), 0);
    const QString target = fixture.path(QStringLiteral("readme-saved.txt"));
    QString proposed;
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString& file, const QString&) { proposed = file; return target; });
    attachments->activateAttachment(1);
    QTRY_COMPARE(attachments->getRunningCount(), 0);
    QVERIFY(proposed.endsWith(QStringLiteral("readme.txt")));
    QCOMPARE(PanelsTestHelper::readFile(target), QByteArray("data of readme.txt"));
    QCOMPARE(fixture.window->getDocumentTabs().size(), tabCount);

    // The PDF: a new tab, read from the memory
    pdf::PDFAppPanelFileDialogs::setSaveHandler([](QWidget*, const QString&, const QString&, const QString&) { return QString(); });
    attachments->activateAttachment(0);
    QTRY_VERIFY(PanelsTestHelper::findMemoryTab(fixture, QStringLiteral("inner.pdf")));
    pdf::PDFAppDocumentTab* innerTab = PanelsTestHelper::findMemoryTab(fixture, QStringLiteral("inner.pdf"));
    QTRY_VERIFY(innerTab->getDocument()->isReady());
    pdf::PDFAppDocument* document = innerTab->getDocument();
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(3));
    QVERIFY(document->getFilePath().isEmpty());
    QVERIFY(document->isCopy());
    QVERIFY(document->isModified());
    QCOMPARE(document->getUnsavedChangeCount(), -1);
    QCOMPARE(document->getOriginalData(), inner);
    QCOMPARE(document->getOriginFilePath(), QFileInfo(path).canonicalFilePath());
    QCOMPARE(innerTab->getTabTitle(), QStringLiteral("inner.pdf"));
    QCOMPARE(fixture.window->getDocumentTabs().size(), tabCount + 1);

    // Not recorded in Recent, the registry does not find it by a path
    fixture.settle();
    QCOMPARE(fixture.context->getRecent().getFiles().size(), recentCount);
    QVERIFY(!fixture.context->getDocumentRegistry()->findByCanonicalPath(QString()));

    // The same attachment again: another tab (a copy, no file to find)
    attachments->openAttachment(0);
    QTRY_COMPARE(fixture.window->getDocumentTabs().size(), tabCount + 2);

    // A PDF attachment, which is damaged: the open-failed dialog names the attachment
    const QString damaged = PanelsTestHelper::attachmentFiles(fixture.folder(), QStringLiteral("damaged-attachment.pdf"), { { QStringLiteral("broken.pdf"), QByteArray("not a PDF at all") } });
    pdf::PDFAppDocumentTab* damagedTab = fixture.open(damaged);
    pdf::PDFAppAttachmentsPanel* damagedAttachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(damagedTab, QStringLiteral("attachments"));
    QVERIFY(damagedAttachments);
    const int countBefore = fixture.window->getDocumentTabs().size();
    QVERIFY(damagedAttachments->openAttachment(0));
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    QCOMPARE(fixture.window->getDocumentTabs().size(), countBefore);
    fixture.closeMessageBoxes();
}

void AppDocumentPanelsTest::attachmentsOpenEncrypted()
{
    // The password screen of an encrypted attachment works from the memory too
    pdftest::AppDocumentFixture fixture;
    const QByteArray secret = PanelsTestHelper::readFile(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(!secret.isEmpty());
    const QString path = PanelsTestHelper::attachmentFiles(fixture.folder(), QStringLiteral("with-secret.pdf"), { { QStringLiteral("secret.pdf"), secret } });
    pdf::PDFAppDocumentTab* tab = fixture.open(path);
    pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);
    QVERIFY(attachments->openAttachment(0));
    QTRY_VERIFY(PanelsTestHelper::findMemoryTab(fixture, QStringLiteral("secret.pdf")));
    QPointer<pdf::PDFAppDocumentTab> secretTab = PanelsTestHelper::findMemoryTab(fixture, QStringLiteral("secret.pdf"));
    QTRY_COMPARE(secretTab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);
    QVERIFY(secretTab->isStateScreenShown());

    // A wrong password, then the right one
    QVERIFY(secretTab->getLoader()->setPassword(QStringLiteral("wrong")));
    QTRY_VERIFY(secretTab->getDocument()->isPasswordWrong());
    QVERIFY(secretTab->getLoader()->setPassword(pdftest::AppDocumentSamples::getUserPassword()));
    QTRY_VERIFY(secretTab->getDocument()->isReady());
    QCOMPARE(secretTab->getDocument()->getPageCount(), pdf::PDFInteger(2));
    QVERIFY(secretTab->getDocument()->isCopy());
    QVERIFY(secretTab->getDocument()->getFilePath().isEmpty());
    QCOMPARE(secretTab->getTabTitle(), QStringLiteral("secret.pdf"));
    QVERIFY(secretTab->isTabPasswordProtected());

    // An empty document from the memory fails (the loader refuses a second start); a standalone tab, deleted at
    // the end of the function on purpose (a deliberate synchronous deletion)
    std::unique_ptr<pdf::PDFAppDocumentTab, pdftest::AppDocumentFixture::DeleteNow> emptyTab(new pdf::PDFAppDocumentTab(fixture.context.get(), nullptr));
    QVERIFY(emptyTab->openFromMemory(QByteArray(), QStringLiteral("empty.pdf"), QString()));
    QVERIFY(!emptyTab->openFromMemory(QByteArray("x"), QStringLiteral("again.pdf"), QString()));
    QTRY_COMPARE(emptyTab->getDocument()->getState(), pdf::PDFAppDocumentState::Failed);
    QCOMPARE(emptyTab->getDocument()->getTitle(), QStringLiteral("empty.pdf"));
}

void AppDocumentPanelsTest::attachmentsMarkOfTheWeb()
{
#ifdef Q_OS_WIN
    // O18: a saved attachment takes over the Mark of the Web of its PDF (NTFS)
    pdftest::AppDocumentFixture fixture;
    const QByteArray inner = PanelsTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("motw-inner.pdf"), 1));
    const QString path = PanelsTestHelper::attachmentFiles(fixture.folder(), QStringLiteral("downloaded.pdf"), { { QStringLiteral("notes.txt"), QByteArray("data of notes.txt") },
                                                                                                               { QStringLiteral("inner.pdf"), inner } });
    const QByteArray zone("[ZoneTransfer]\r\nZoneId=3\r\nHostUrl=https://example.com/downloaded.pdf\r\n");
    {
        QFile stream(QDir::toNativeSeparators(path) + QStringLiteral(":Zone.Identifier"));
        if (!stream.open(QIODevice::WriteOnly) || stream.write(zone) != zone.size())
        {
            QSKIP("The folder of the test has no alternate data streams (not NTFS)");
        }
    }

    pdf::PDFAppDocumentTab* tab = fixture.open(path);
    pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);
    const QString target = fixture.path(QStringLiteral("notes-saved.txt"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString&, const QString&) { return target; });
    attachments->saveAttachment(1);
    QTRY_COMPARE(attachments->getRunningCount(), 0);
    QCOMPARE(PanelsTestHelper::readFile(target), QByteArray("data of notes.txt"));
    QCOMPARE(PanelsTestHelper::readFile(QDir::toNativeSeparators(target) + QStringLiteral(":Zone.Identifier")), zone);

    // A PDF opened from the memory keeps the file of its origin for its own attachments
    attachments->openAttachment(0);
    QTRY_VERIFY(PanelsTestHelper::findMemoryTab(fixture, QStringLiteral("inner.pdf")));
    QCOMPARE(PanelsTestHelper::findMemoryTab(fixture, QStringLiteral("inner.pdf"))->getDocument()->getOriginFilePath(), QFileInfo(path).canonicalFilePath());

    // Without a mark nothing is written, and nothing fails
    const QString plain = fixture.path(QStringLiteral("plain.txt"));
    const QString copy = fixture.path(QStringLiteral("copy.txt"));
    QFile plainFile(plain);
    QVERIFY(plainFile.open(QIODevice::WriteOnly));
    plainFile.write("x");
    plainFile.close();
    QFile copyFile(copy);
    QVERIFY(copyFile.open(QIODevice::WriteOnly));
    copyFile.write("y");
    copyFile.close();
    QVERIFY(!pdf::PDFAppAttachments::copyMarkOfTheWeb(plain, copy));
    QVERIFY(!QFile::exists(QDir::toNativeSeparators(copy) + QStringLiteral(":Zone.Identifier")));
    QVERIFY(!pdf::PDFAppAttachments::copyMarkOfTheWeb(QString(), copy));
    QVERIFY(!pdf::PDFAppAttachments::copyMarkOfTheWeb(path, QString()));
    QVERIFY(pdf::PDFAppAttachments::copyMarkOfTheWeb(path, copy));
    QCOMPARE(PanelsTestHelper::readFile(QDir::toNativeSeparators(copy) + QStringLiteral(":Zone.Identifier")), zone);
#else
    QVERIFY(!pdf::PDFAppAttachments::copyMarkOfTheWeb(QStringLiteral("/tmp/a.pdf"), QStringLiteral("/tmp/b.txt")));
    QSKIP("The Mark of the Web is a stream of NTFS (Windows only)");
#endif
}

void AppDocumentPanelsTest::attachmentsRefused()
{
    // Programs and scripts are never opened: a click saves them as any other file
    pdftest::AppDocumentFixture fixture;
    const QString path = PanelsTestHelper::attachments(fixture.folder(), QStringLiteral("refused.pdf"),
                                                       { QStringLiteral("setup.exe"), QStringLiteral("run.BAT"), QStringLiteral("invoice.pdf.exe"),
                                                         QStringLiteral("tool.exe."), QStringLiteral("script.js"), QStringLiteral("x.ps1") });
    pdf::PDFAppDocumentTab* tab = fixture.open(path);
    pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);
    QCOMPARE(attachments->getModel()->rowCount(), 6);
    const int tabCount = fixture.window->getDocumentTabs().size();

    int dialogs = 0;
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString&, const QString&) { ++dialogs; return QString(); });
    for (int row = 0; row < 6; ++row)
    {
        QVERIFY(!attachments->openAttachment(row));
        attachments->activateAttachment(row);
        fixture.settle();
        QCOMPARE(attachments->getRunningCount(), 0);
        QVERIFY(!PanelsTestHelper::findMessageBox(QString()));
    }
    QCOMPARE(dialogs, 6);
    QCOMPARE(fixture.window->getDocumentTabs().size(), tabCount);

    // A program can be saved (D8)
    const QString target = fixture.path(QStringLiteral("setup-saved.bin"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString&, const QString&) { return target; });
    attachments->saveAttachment(0);
    QTRY_VERIFY(QFile::exists(target));
    QVERIFY(!(QFileInfo(target).permissions() & (QFileDevice::ExeOwner | QFileDevice::ExeOther | QFileDevice::ExeGroup)));
}

void AppDocumentPanelsTest::attachmentsFileNames()
{
    using pdf::PDFAppAttachments;
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("../../etc/passwd")), QStringLiteral("passwd"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("C:\\Windows\\evil.txt")), QStringLiteral("evil.txt"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("..")), QStringLiteral("attachment"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QString()), QStringLiteral("attachment"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("a:b*c?.txt")), QStringLiteral("a_b_c_.txt"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("file.txt:evil.exe")), QStringLiteral("file.txt_evil.exe"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("tool.exe. . ")), QStringLiteral("tool.exe"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("CON.txt")), QStringLiteral("_CON.txt"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("nul")), QStringLiteral("_nul"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral(".hidden")), QStringLiteral("hidden"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("a\x01\x7f" "b.txt")), QStringLiteral("a__b.txt"));
    QCOMPARE(PDFAppAttachments::sanitizeFileName(QStringLiteral("x\u202Etxt.exe")), QStringLiteral("x_txt.exe"));

    const QString longName = QString(500, QChar(u'a')) + QStringLiteral(".docx");
    const QString shortened = PDFAppAttachments::sanitizeFileName(longName);
    QCOMPARE(shortened.size(), PDFAppAttachments::MAXIMUM_FILE_NAME_LENGTH);
    QVERIFY(shortened.endsWith(QStringLiteral(".docx")));

    QVERIFY(PDFAppAttachments::isExecutable(QStringLiteral("SETUP.EXE")));
    QVERIFY(PDFAppAttachments::isExecutable(QStringLiteral("invoice.pdf.exe")));
    QVERIFY(PDFAppAttachments::isExecutable(QStringLiteral("tool.exe.")));
    QVERIFY(PDFAppAttachments::isExecutable(QStringLiteral("x/y/run.sh")));
    QVERIFY(PDFAppAttachments::isExecutable(QStringLiteral("app.AppImage")));
    QVERIFY(PDFAppAttachments::isExecutable(QStringLiteral("macro.vbs")));
    QVERIFY(!PDFAppAttachments::isExecutable(QStringLiteral("report.pdf")));
    QVERIFY(!PDFAppAttachments::isExecutable(QStringLiteral("readme")));
    QVERIFY(!PDFAppAttachments::isExecutable(QStringLiteral("data.csv")));
    QVERIFY(PDFAppAttachments::isPdf(QStringLiteral("Inner.PDF")));
    QVERIFY(!PDFAppAttachments::isPdf(QStringLiteral("inner.pdf.exe")));

    // Random names never crash and never give a path or an executable outside of the list
    QRandomGenerator random(7);
    for (int i = 0; i < 2000; ++i)
    {
        QString name;
        const int length = random.bounded(0, 300);
        for (int j = 0; j < length; ++j)
        {
            name.append(QChar(char16_t(random.bounded(1, 0xFFFF))));
        }
        const QString result = PDFAppAttachments::sanitizeFileName(name);
        QVERIFY(!result.isEmpty());
        QVERIFY(result.size() <= PDFAppAttachments::MAXIMUM_FILE_NAME_LENGTH + 1);
        QVERIFY(!result.contains(QChar(u'/')) && !result.contains(QChar(u'\\')) && !result.contains(QChar(u':')));
        QVERIFY(!result.startsWith(QChar(u'.')));
    }
}

void AppDocumentPanelsTest::attachmentsDeletedDuringWrite()
{
    pdftest::AppDocumentFixture fixture;
    const QByteArray inner = PanelsTestHelper::readFile(pdftest::AppDocumentSamples::large(fixture.folder(), 300));
    const QString path = PanelsTestHelper::attachmentFiles(fixture.folder(), QStringLiteral("deleted.pdf"), { { QStringLiteral("a.txt"), QByteArray("data of a.txt") },
                                                                                                            { QStringLiteral("inner.pdf"), inner } });
    pdf::PDFAppDocumentTab* tab = fixture.open(path);
    pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);
    const int tabCount = fixture.window->getDocumentTabs().size();

    // The tab closed while the writes and the decoding of a PDF run: the results
    // are dropped (no new tab), nothing crashes
    const QString target = fixture.path(QStringLiteral("late.txt"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString&, const QString&) { return target; });
    for (int i = 0; i < 5; ++i)
    {
        attachments->saveAttachment(i % 2);
    }
    QVERIFY(attachments->openAttachment(1));
    fixture.window->closeTab(tab);
    fixture.settle();
    QThreadPool::globalInstance()->waitForDone(10000);
    fixture.settle();
    QCOMPARE(fixture.window->getDocumentTabs().size(), tabCount - 1);

    // The new tab closed, while it reads the document from the memory; the window
    // deleted, while another one reads
    tab = fixture.open(path);
    attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);
    QVERIFY(attachments->openAttachment(1));
    QTRY_VERIFY(PanelsTestHelper::findMemoryTab(fixture, QStringLiteral("inner.pdf")));
    QPointer<pdf::PDFAppDocumentTab> innerTab = PanelsTestHelper::findMemoryTab(fixture, QStringLiteral("inner.pdf"));
    if (innerTab->getDocument()->getState() == pdf::PDFAppDocumentState::Loading)
    {
        fixture.window->closeTab(innerTab);
    }
    else
    {
        // Already read (a fast machine): the copy asks about its changes - Don't Save
        pdftest::AppDocumentFixture::deleteNow(innerTab.data());
    }
    fixture.settle();
    QVERIFY(attachments->openAttachment(1));
    QTRY_VERIFY(PanelsTestHelper::findMemoryTab(fixture, QStringLiteral("inner.pdf")));
    pdftest::AppDocumentFixture::deleteNow(fixture.window.data());
    QThreadPool::globalInstance()->waitForDone(10000);
    fixture.settle();
}

void AppDocumentPanelsTest::attachmentsDocumentChanged()
{
    // The document changes while the save dialog is open: the rows change with it,
    // but the chosen attachment is written - never the attachment, which has its
    // row now
    pdftest::AppDocumentFixture fixture;
    const QString first = PanelsTestHelper::attachments(fixture.folder(), QStringLiteral("first.pdf"), { QStringLiteral("a-readme.txt"), QStringLiteral("b-data.txt") });
    const QString second = PanelsTestHelper::attachments(fixture.folder(), QStringLiteral("second.pdf"), { QStringLiteral("a-readme.txt"), QStringLiteral("b-evil.exe") });
    QVERIFY(!first.isEmpty() && !second.isEmpty());
    pdf::PDFAppDocumentTab* tab = fixture.open(first);
    pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
    QVERIFY(attachments);
    QCOMPARE(attachments->getModel()->getAttachment(1)->name, QStringLiteral("b-data.txt"));

    const QString chosen = fixture.path(QStringLiteral("chosen-first.bin"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString& proposed, const QString&)
    {
        if (!proposed.endsWith(QStringLiteral("b-data.txt")))
        {
            return QString();
        }
        PanelsTestHelper::replaceDocument(tab, second);
        return chosen;
    });
    attachments->saveAttachment(1);
    QTRY_COMPARE(attachments->getRunningCount(), 0);
    fixture.settle();
    QCOMPARE(attachments->getModel()->getAttachment(1)->name, QStringLiteral("b-evil.exe"));
    QCOMPARE(PanelsTestHelper::readFile(chosen), QByteArray("data of b-data.txt"));

    // The save dialog: the document changes back while it runs
    const QString target = fixture.path(QStringLiteral("chosen.bin"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString& proposed, const QString&)
    {
        if (!proposed.endsWith(QStringLiteral("b-evil.exe")))
        {
            return QString();
        }
        PanelsTestHelper::replaceDocument(tab, first);
        return target;
    });
    attachments->saveAttachment(1);
    QTRY_COMPARE(attachments->getRunningCount(), 0);
    fixture.settle();
    QCOMPARE(attachments->getModel()->getAttachment(1)->name, QStringLiteral("b-data.txt"));
    QFile savedFile(target);
    QVERIFY(savedFile.open(QIODevice::ReadOnly));
    QCOMPARE(savedFile.readAll(), QByteArray("data of b-evil.exe"));
}

void AppDocumentPanelsTest::bookmarkRepository()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFBookmarkRepository repository(fixture.context->getDatabase());
    const QString file = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("book.pdf"));

    qint64 id5 = 0;
    qint64 id2 = 0;
    qint64 id9 = 0;
    QVERIFY(!repository.addBookmark(file, 5, QStringLiteral("Five"), &id5).isError());
    QVERIFY(!repository.addBookmark(file, 9, QStringLiteral("Nine"), &id9).isError());
    QVERIFY(!repository.addBookmark(file, 2, QStringLiteral("  Two\twith\ntabs  "), &id2).isError());
    QVERIFY(id5 > 0 && id2 > 0 && id9 > 0);

    // In the order of the pages
    std::vector<pdf::PDFBookmark> bookmarks = repository.getBookmarks(file);
    QCOMPARE(bookmarks.size(), size_t(3));
    QCOMPARE(bookmarks[0].page, qint64(2));
    QCOMPARE(bookmarks[0].title, QStringLiteral("Two with tabs"));
    QCOMPARE(bookmarks[2].page, qint64(9));

    // Reorder (unknown and duplicate ids are ignored), rename, remove
    QVERIFY(!repository.setOrder(file, { id9, id9, 12345, id2 }).isError());
    bookmarks = repository.getBookmarks(file);
    QCOMPARE(bookmarks[0].id, id9);
    QCOMPARE(bookmarks[1].id, id2);
    QCOMPARE(bookmarks[2].id, id5);
    QVERIFY(!repository.renameBookmark(id5, QString(1000, QChar(u'x'))).isError());
    QCOMPARE(repository.getBookmarks(file)[2].title.size(), pdf::PDFBookmarkRepository::MAXIMUM_TITLE_LENGTH);
    QVERIFY(!repository.removeBookmark(id9).isError());
    QCOMPARE(repository.getBookmarks(file).size(), size_t(2));

    // Another file is separate; invalid input is refused
    QVERIFY(repository.getBookmarks(QDir(fixture.folder()).absoluteFilePath(QStringLiteral("other.pdf"))).empty());
    QVERIFY(repository.addBookmark(QString(), 1, QString()).isError());
    QVERIFY(repository.addBookmark(QStringLiteral("relative.pdf"), 1, QString()).isError());
    QVERIFY(repository.addBookmark(file, -1, QString()).isError());
    QVERIFY(repository.addBookmark(file, pdf::PDFBookmarkRepository::MAXIMUM_PAGE + 1, QString()).isError());
    QVERIFY(repository.setOrder(QString(), { }).isError());
    QVERIFY(repository.importBookmarks(QString(), { }).isError());
    QVERIFY(repository.getBookmarks(QStringLiteral("\\\\.\\PhysicalDrive0")).empty());

    // Import: duplicates skipped, sorted by the pages
    int added = 0;
    QVERIFY(!repository.importBookmarks(file, { { 2, QStringLiteral("Two with tabs") }, { 0, QStringLiteral("Zero") }, { 7, QString() }, { -3, QString() } }, &added).isError());
    QCOMPARE(added, 2);
    bookmarks = repository.getBookmarks(file);
    QCOMPARE(bookmarks.size(), size_t(4));
    QCOMPARE(bookmarks.front().page, qint64(0));

    // A database without a connection
    pdf::PDFBookmarkRepository empty(nullptr);
    QVERIFY(empty.getBookmarks(file).empty());
    QVERIFY(empty.addBookmark(file, 1, QString()).isError());
}

void AppDocumentPanelsTest::bookmarkRepositoryHostileRows()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("hostile.pdf"));
    pdf::PDFDatabaseConnection* connection = fixture.context->getDatabase()->getConnection();
    {
        pdf::PDFDatabaseTransaction transaction(connection);
        QVERIFY(transaction.isActive());
        QVERIFY(!connection->execute("INSERT INTO bookmark(file_path, page, title, auto, position) VALUES "
                                     "('x', 1, 'not my file', 0, 1)").isError());
        pdf::PDFDatabaseStatement statement(connection, "INSERT INTO bookmark(file_path, page, title, auto, position) VALUES (?1, ?2, ?3, ?4, ?5)");
        const QList<QVariantList> rows =
        {
            { 1, QStringLiteral("good"), 0, 1 },
            { QStringLiteral("text page"), QStringLiteral("bad page"), 0, 2 },
            { -5, QStringLiteral("negative"), 0, 3 },
            { qint64(1) << 60, QStringLiteral("huge"), 0, 4 },
            { 3, QByteArray("blob title"), 0, 5 },
            { 4, QStringLiteral("auto of another version"), 1, 6 },
            { 5, QString(5000, QChar(u'y')), 0, QStringLiteral("text position") },
            { 6, QStringLiteral(""), 0, 2.5 }
        };
        for (const QVariantList& row : rows)
        {
            statement.bindText(1, file);
            for (int i = 0; i < row.size(); ++i)
            {
                statement.bindVariant(i + 2, row[i]);
            }
            QVERIFY2(statement.execute(), qPrintable(statement.getError().toString()));
        }
        QVERIFY(transaction.commit());
    }

    const std::vector<pdf::PDFBookmark> bookmarks = pdf::PDFBookmarkRepository(fixture.context->getDatabase()).getBookmarks(file);
    QStringList titles;
    for (const pdf::PDFBookmark& bookmark : bookmarks)
    {
        titles << bookmark.title;
        QVERIFY(bookmark.page >= 0 && bookmark.page <= pdf::PDFBookmarkRepository::MAXIMUM_PAGE);
        QVERIFY(bookmark.title.size() <= pdf::PDFBookmarkRepository::MAXIMUM_TITLE_LENGTH);
    }
    QVERIFY(titles.contains(QStringLiteral("good")));
    QVERIFY(!titles.contains(QStringLiteral("bad page")));
    QVERIFY(!titles.contains(QStringLiteral("negative")));
    QVERIFY(!titles.contains(QStringLiteral("huge")));
    QVERIFY(!titles.contains(QStringLiteral("auto of another version")));
    QVERIFY(titles.contains(QString()));

    // A document with these rows shows the valid ones only
    QVERIFY(QFile::copy(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("source.pdf"), 7), file));
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    pdf::PDFAppBookmarksPanel* panel = PanelsTestHelper::panel<pdf::PDFAppBookmarksPanel>(tab, QStringLiteral("bookmarks"));
    QVERIFY(panel);
    QVERIFY(panel->getModel()->rowCount() >= 1);
}

void AppDocumentPanelsTest::bookmarkJson()
{
    std::vector<pdf::PDFBookmark> bookmarks(2);
    bookmarks[0].page = 0;
    bookmarks[0].title = QStringLiteral("First");
    bookmarks[1].page = 4;
    bookmarks[1].title = QStringLiteral("Fünfte – \"quoted\"");
    const QByteArray json = pdf::PDFBookmarkRepository::toJson(bookmarks);

    std::vector<pdf::PDFBookmarkEntry> entries;
    QString error;
    QVERIFY(pdf::PDFBookmarkRepository::fromJson(json, 10, &entries, &error));
    QCOMPARE(entries.size(), size_t(2));
    QCOMPARE(entries[1].page, qint64(4));
    QCOMPARE(entries[1].title, bookmarks[1].title);

    // Pages out of the document are skipped
    QVERIFY(pdf::PDFBookmarkRepository::fromJson(json, 3, &entries, &error));
    QCOMPARE(entries.size(), size_t(1));

    // Not bookmarks, a newer version, a huge file, hostile entries
    QVERIFY(!pdf::PDFBookmarkRepository::fromJson(QByteArray("not json"), 10, &entries, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!pdf::PDFBookmarkRepository::fromJson(QByteArray("[1,2,3]"), 10, &entries, &error));
    QVERIFY(!pdf::PDFBookmarkRepository::fromJson(QByteArray("{\"format\":\"other\",\"version\":1,\"bookmarks\":[]}"), 10, &entries, &error));
    QVERIFY(!pdf::PDFBookmarkRepository::fromJson(QByteArray("{\"format\":\"pdf4qt-bookmarks\",\"version\":99,\"bookmarks\":[]}"), 10, &entries, &error));
    QVERIFY(!pdf::PDFBookmarkRepository::fromJson(QByteArray(pdf::PDFBookmarkRepository::MAXIMUM_IMPORT_SIZE + 1, ' '), 10, &entries, &error));
    QVERIFY(pdf::PDFBookmarkRepository::fromJson(QByteArray("{\"format\":\"pdf4qt-bookmarks\",\"version\":1,\"bookmarks\":["
                                                            "{\"page\":\"3\"},{\"page\":1.5},{\"page\":-1},{\"page\":1e300},{\"page\":0},null,7,"
                                                            "{\"page\":2,\"title\":{\"x\":1}},{\"page\":3,\"title\":\"ok\\u0001\"}]}"), 10, &entries, &error));
    QCOMPARE(entries.size(), size_t(2));
    QCOMPARE(entries[0].page, qint64(1));
    QVERIFY(entries[0].title.isEmpty());
    QCOMPARE(entries[1].title, QStringLiteral("ok"));

    QCOMPARE(pdf::PDFBookmarkRepository::normalizeTitle(QString(300, QChar(u'a'))).size(), pdf::PDFBookmarkRepository::MAXIMUM_TITLE_LENGTH);
    QString surrogates;
    for (int i = 0; i < 200; ++i)
    {
        surrogates += QString::fromUcs4(U"\U0001F600");
    }
    const QString cut = pdf::PDFBookmarkRepository::normalizeTitle(surrogates);
    QVERIFY(!cut.back().isHighSurrogate());
}

void AppDocumentPanelsTest::bookmarksPanel()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::outline(fixture.folder()));
    pdf::PDFAppBookmarksPanel* panel = PanelsTestHelper::panel<pdf::PDFAppBookmarksPanel>(tab, QStringLiteral("bookmarks"));
    QVERIFY(panel);
    QCOMPARE(panel->getModel()->rowCount(), 0);
    QCOMPARE(panel->getSubtitle(), QStringLiteral("No bookmarks"));
    QVERIFY(panel->getAddButton()->isEnabled());
    QCOMPARE(panel->getAddButton()->size(), QSize(32, 32));

    // Add (the header button) of the current page: the title of its chapter
    tab->getView()->goToPage(2);
    fixture.settle();
    panel->getAddButton()->click();
    QTRY_COMPARE(panel->getModel()->rowCount(), 1);
    QCOMPARE(panel->getModel()->index(0).data().toString(), QStringLiteral("Page 3"));
    QCOMPARE(panel->getModel()->index(0).data(pdf::PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("Section 1.1"));
    QVERIFY(panel->getModel()->index(0).data(pdf::PDFComponentRoles::TagRole).toString().isEmpty());
    QCOMPARE(panel->getSubtitle(), QStringLiteral("1 bookmark"));

    // The bookmark of the current page is selected
    QTRY_VERIFY(panel->getListView()->selectionModel()->isSelected(panel->getModel()->index(0)));

    // The same page is not added twice
    panel->getAddButton()->click();
    fixture.settle();
    QCOMPARE(panel->getModel()->rowCount(), 1);

    // A click goes to the page
    tab->getView()->goToPage(0);
    fixture.settle();
    panel->goToBookmark(0);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));

    // The More menu
    QPointer<QMenu> menu = panel->createMoreMenu();
    QVERIFY(PanelsTestHelper::findAction(menu, QStringLiteral("exportBookmarks"))->isEnabled());
    QVERIFY(PanelsTestHelper::findAction(menu, QStringLiteral("importBookmarks"))->isEnabled());
    QVERIFY(PanelsTestHelper::findAction(menu, QStringLiteral("generateBookmarks"))->isCheckable());
    QVERIFY(!PanelsTestHelper::findAction(menu, QStringLiteral("generateBookmarks"))->isChecked());
    delete menu;
    panel->getMoreButton()->click();
    fixture.settle();
    QMenu* shown = panel->findChild<QMenu*>(QStringLiteral("bookmarkMoreMenu"));
    QVERIFY(shown);
    shown->close();
    fixture.settle();

    // Keyboard: Enter goes to the page
    tab->getView()->goToPage(4);
    fixture.settle();
    panel->getListView()->setCurrentIndex(panel->getModel()->index(0));
    QTest::keyClick(panel->getListView(), Qt::Key_Return);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));

    // Invalid rows
    panel->goToBookmark(-1);
    panel->renameBookmark(100);
    panel->moveBookmark(100, 1);
    panel->removeBookmark(-3);
    QVERIFY(!panel->createContextMenu(100));
}

void AppDocumentPanelsTest::bookmarksCommands()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 10));
    QVERIFY(tab);
    pdf::PDFAppDocumentView* view = tab->getView();

    // The commands work without the panel being shown
    QVERIFY(!PanelsTestHelper::sidebar(tab)->findPanel(QStringLiteral("bookmarks")));
    for (const QString& command : pdf::PDFAppDocumentCommandTable::getCommands(pdf::PDFAppDocumentPackage::Panels))
    {
        QVERIFY2(tab->isCommandEnabled(command), qPrintable(command));
    }

    for (const int page : { 7, 2, 5 })
    {
        view->goToPage(page);
        fixture.settle();
        QVERIFY(tab->executeCommand(pdf::PDFAppCommands::addBookmark()));
    }
    const std::vector<pdf::PDFAppBookmarkItem> items = pdf::PDFAppBookmarks::getItems(fixture.context.get(), tab->getDocument());
    QCOMPARE(items.size(), size_t(3));
    QCOMPARE(items[0].page, pdf::PDFInteger(2));
    QCOMPARE(items[2].page, pdf::PDFInteger(7));

    // Next / previous by the pages
    view->goToPage(0);
    fixture.settle();
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::nextBookmark()));
    QTRY_COMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(2));
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::nextBookmark()));
    QTRY_COMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(5));
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::nextBookmark()));
    QTRY_COMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(7));
    QVERIFY(!pdf::PDFAppBookmarks::goToNext(view, true));
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::previousBookmark()));
    QTRY_COMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(5));
    view->goToPage(1);
    fixture.settle();
    QVERIFY(!pdf::PDFAppBookmarks::goToNext(view, false));

    // The panel shows them
    pdf::PDFAppBookmarksPanel* panel = PanelsTestHelper::panel<pdf::PDFAppBookmarksPanel>(tab, QStringLiteral("bookmarks"));
    QCOMPARE(panel->getModel()->rowCount(), 3);

    // Defensive: no view, no document
    QVERIFY(!pdf::PDFAppBookmarks::goToNext(nullptr, true));
    QCOMPARE(pdf::PDFAppBookmarks::addCurrentPage(nullptr, nullptr), qint64(0));
    pdf::PDFAppBookmarks::exportBookmarks(nullptr, nullptr);
    pdf::PDFAppBookmarks::importBookmarks(nullptr, nullptr);
    QVERIFY(pdf::PDFAppBookmarks::getItems(nullptr, nullptr).empty());
    QVERIFY(pdf::PDFAppBookmarks::getDefaultTitle(nullptr, 0).isEmpty());
}

void AppDocumentPanelsTest::bookmarksAutoGenerate()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::outline(fixture.folder()));
    pdf::PDFAppBookmarksPanel* panel = PanelsTestHelper::panel<pdf::PDFAppBookmarksPanel>(tab, QStringLiteral("bookmarks"));
    QVERIFY(panel);

    // O10: off by default
    QVERIFY(!fixture.context->getSettings().getBool(pdf::PDFSettingKeys::bookmarksAutoGenerate()));
    tab->getView()->goToPage(3);
    fixture.settle();
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::addBookmark()));
    QTRY_COMPARE(panel->getModel()->rowCount(), 1);

    // On: the main chapters (Introduction p1, Chapter 1 p2, Appendix p5) merged by the pages
    QPointer<QMenu> menu = panel->createMoreMenu();
    PanelsTestHelper::findAction(menu, QStringLiteral("generateBookmarks"))->setChecked(true);
    delete menu;
    QTRY_COMPARE(panel->getModel()->rowCount(), 4);

    // A personal bookmark of a chapter page replaces its generated bookmark
    tab->getView()->goToPage(4);
    fixture.settle();
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::addBookmark()));
    QTRY_VERIFY(panel->getModel()->index(3).data(pdf::PDFComponentRoles::TagRole).toString().isEmpty());
    QCOMPARE(panel->getModel()->rowCount(), 4);
    panel->removeBookmark(3);
    QTRY_COMPARE(panel->getModel()->index(3).data(pdf::PDFComponentRoles::TagRole).toString(), QStringLiteral("Auto"));
    QCOMPARE(panel->getModel()->index(0).data(pdf::PDFComponentRoles::TagRole).toString(), QStringLiteral("Auto"));
    QCOMPARE(panel->getModel()->index(0).data(pdf::PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("Introduction"));
    QCOMPARE(panel->getModel()->index(2).data().toString(), QStringLiteral("Page 4"));
    QVERIFY(panel->getModel()->index(2).data(pdf::PDFComponentRoles::TagRole).toString().isEmpty());
    QCOMPARE(panel->getModel()->index(3).data(pdf::PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("Appendix"));

    // A generated bookmark has only Go to Page
    menu = panel->createContextMenu(0);
    QCOMPARE(menu->actions().size(), 1);
    delete menu;
    panel->removeBookmark(0);
    panel->renameBookmark(0);
    panel->moveBookmark(0, 1);
    fixture.settle();
    QCOMPARE(panel->getModel()->rowCount(), 4);

    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::bookmarksAutoGenerate(), false).isError());
    QTRY_COMPARE(panel->getModel()->rowCount(), 1);
}

void AppDocumentPanelsTest::bookmarksExportImport()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 6));
    pdf::PDFAppDocumentView* view = tab->getView();
    for (const int page : { 1, 4 })
    {
        view->goToPage(page);
        fixture.settle();
        QVERIFY(tab->executeCommand(pdf::PDFAppCommands::addBookmark()));
    }

    const QString exported = fixture.path(QStringLiteral("bookmarks.json"));
    QString proposed;
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString& file, const QString&) { proposed = file; return exported; });
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::exportBookmarks()));
    fixture.settle();
    QVERIFY(proposed.endsWith(QStringLiteral("simple-bookmarks.json")));
    QVERIFY(QFile::exists(exported));

    // Import into another document
    pdf::PDFAppDocumentTab* other = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("other.pdf"), 3));
    pdf::PDFAppPanelFileDialogs::setOpenHandler([&](QWidget*, const QString&, const QString&, const QString&) { return exported; });
    QVERIFY(other->executeCommand(pdf::PDFAppCommands::importBookmarks()));
    fixture.settle();
    const std::vector<pdf::PDFAppBookmarkItem> items = pdf::PDFAppBookmarks::getItems(fixture.context.get(), other->getDocument());
    // Page 5 (index 4) is outside of the 3 pages
    QCOMPARE(items.size(), size_t(1));
    QCOMPARE(items[0].page, pdf::PDFInteger(1));

    // Hostile files: not JSON, too large, missing
    const QString broken = fixture.path(QStringLiteral("broken.json"));
    QFile brokenFile(broken);
    QVERIFY(brokenFile.open(QIODevice::WriteOnly));
    brokenFile.write("{ not json");
    brokenFile.close();
    pdf::PDFAppPanelFileDialogs::setOpenHandler([&](QWidget*, const QString&, const QString&, const QString&) { return broken; });
    other->executeCommand(pdf::PDFAppCommands::importBookmarks());
    QTRY_VERIFY(PanelsTestHelper::findMessageBox(QStringLiteral("bookmarkErrorBox")));
    fixture.closeMessageBoxes();

    const QString huge = fixture.path(QStringLiteral("huge.json"));
    QFile hugeFile(huge);
    QVERIFY(hugeFile.open(QIODevice::WriteOnly));
    hugeFile.write(QByteArray(pdf::PDFBookmarkRepository::MAXIMUM_IMPORT_SIZE + 10, ' '));
    hugeFile.close();
    pdf::PDFAppPanelFileDialogs::setOpenHandler([&](QWidget*, const QString&, const QString&, const QString&) { return huge; });
    other->executeCommand(pdf::PDFAppCommands::importBookmarks());
    QTRY_VERIFY(PanelsTestHelper::findMessageBox(QStringLiteral("bookmarkErrorBox")));
    fixture.closeMessageBoxes();

    pdf::PDFAppPanelFileDialogs::setOpenHandler([&](QWidget*, const QString&, const QString&, const QString&) { return fixture.path(QStringLiteral("missing.json")); });
    other->executeCommand(pdf::PDFAppCommands::importBookmarks());
    QTRY_VERIFY(PanelsTestHelper::findMessageBox(QStringLiteral("bookmarkErrorBox")));
    fixture.closeMessageBoxes();

    // A target, which cannot be written
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString&, const QString&) { return fixture.path(QStringLiteral("no/such/folder/x.json")); });
    tab->executeCommand(pdf::PDFAppCommands::exportBookmarks());
    QTRY_VERIFY(PanelsTestHelper::findMessageBox(QStringLiteral("bookmarkErrorBox")));
    fixture.closeMessageBoxes();

    // A document without bookmarks has nothing to export (no dialog)
    bool isAsked = false;
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString&, const QString&) { isAsked = true; return QString(); });
    pdf::PDFAppDocumentTab* empty = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("empty.pdf"), 1));
    empty->executeCommand(pdf::PDFAppCommands::exportBookmarks());
    fixture.settle();    // A0: a handler would answer from the event loop
    QVERIFY(!isAsked);
}

void AppDocumentPanelsTest::bookmarksFileDialogs()
{
    // A0: Export and Import of the bookmarks show the file dialogs of the system without a nested event loop; the
    // bookmarks read before the dialog are written, when the file comes; a tab closed meanwhile writes nothing
    pdftest::AppDocumentFixture fixture;
    PanelsTestHelper::restoreHandlers();
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("dialogs.pdf"), 6));
    pdf::PDFAppDocumentView* view = tab->getView();
    for (const int page : { 1, 4 })
    {
        view->goToPage(page);
        fixture.settle();
        QVERIFY(tab->executeCommand(pdf::PDFAppCommands::addBookmark()));
    }

    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::exportBookmarks()));
    pdf::PDFAppFileDialogRequest* request = pdftest::AppAsyncDialogs::findFileRequest();
    QVERIFY(request);
    QCOMPARE(request->getSettings().mode, pdf::PDFAppFileDialogRequest::Mode::SaveFile);
    QCOMPARE(request->getSettings().title, QStringLiteral("Export Bookmarks"));
    QCOMPARE(request->getSettings().filter, QStringLiteral("Bookmarks (*.json)"));
    QVERIFY(request->getSettings().path.endsWith(QStringLiteral("dialogs-bookmarks.json")));
    QVERIFY(request->getDialog() && request->getDialog()->isVisible());
    const QString exported = fixture.path(QStringLiteral("by the dialog.json"));
    QVERIFY(view->findChild<pdf::PDFAppBookmarksTransfer*>());
    QVERIFY(pdftest::AppAsyncDialogs::answerFile(exported));
    QVERIFY(QFile::exists(exported));
    QCOMPARE(view->getStatusBar()->getMessage(), QStringLiteral("2 bookmarks exported."));
    QVERIFY(!view->findChild<pdf::PDFAppBookmarksTransfer*>());

    // Import into another document by the open dialog
    pdf::PDFAppDocumentTab* other = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("other.pdf"), 6));
    QVERIFY(other->executeCommand(pdf::PDFAppCommands::importBookmarks()));
    request = pdftest::AppAsyncDialogs::findFileRequest();
    QVERIFY(request);
    QCOMPARE(request->getSettings().mode, pdf::PDFAppFileDialogRequest::Mode::OpenFile);
    QCOMPARE(request->getSettings().title, QStringLiteral("Import Bookmarks"));
    QVERIFY(pdf::PDFAppBookmarks::getItems(fixture.context.get(), other->getDocument()).empty());
    QVERIFY(pdftest::AppAsyncDialogs::answerFile(exported));
    const std::vector<pdf::PDFAppBookmarkItem> items = pdf::PDFAppBookmarks::getItems(fixture.context.get(), other->getDocument());
    QCOMPARE(items.size(), size_t(2));
    QCOMPARE(items[0].page, pdf::PDFInteger(1));
    QCOMPARE(items[1].page, pdf::PDFInteger(4));

    // Canceled: the transfer ends without a message
    view->getStatusBar()->showMessage(QStringLiteral("before"), 0);
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::exportBookmarks()));
    QVERIFY(pdftest::AppAsyncDialogs::cancelFile());
    QVERIFY(!pdftest::AppAsyncDialogs::findFileRequest());
    QVERIFY(!view->findChild<pdf::PDFAppBookmarksTransfer*>());
    QCOMPARE(view->getStatusBar()->getMessage(), QStringLiteral("before"));

    // The tab closed while the export dialog is open: the answer is dropped, the dialog stays until it is closed
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::exportBookmarks()));
    QPointer<QFileDialog> dialog = pdftest::AppAsyncDialogs::findFileRequest() ? pdftest::AppAsyncDialogs::findFileRequest()->getDialog() : nullptr;
    QVERIFY(dialog);
    pdftest::AppDocumentFixture::deleteNow(tab);
    fixture.settle();
    QVERIFY(!pdftest::AppAsyncDialogs::findFileRequest());
    QVERIFY(dialog && dialog->isVisible());
    const QString late = fixture.path(QStringLiteral("late.json"));
    dialog->selectFile(late);
    static_cast<QDialog*>(dialog.data())->accept();
    fixture.settle();
    QVERIFY(!QFile::exists(late));
}

/// Thread adding a bookmark by its own connection
class BookmarkWriterThread : public QThread
{
public:
    BookmarkWriterThread(pdf::PDFDatabase* database, QString file) : m_database(database), m_file(std::move(file)) { }

protected:
    virtual void run() override
    {
        pdf::PDFBookmarkRepository(m_database).addBookmark(m_file, 1, QStringLiteral("From another connection"));
    }

private:
    pdf::PDFDatabase* m_database;
    QString m_file;
};

void AppDocumentPanelsTest::bookmarksOtherConnection()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 3));
    pdf::PDFAppBookmarksPanel* panel = PanelsTestHelper::panel<pdf::PDFAppBookmarksPanel>(tab, QStringLiteral("bookmarks"));
    QVERIFY(panel);

    // Another window (connection) adds a bookmark of this file: the panel follows
    BookmarkWriterThread thread(fixture.context->getDatabase(), tab->getDocument()->getFilePath());
    thread.start();
    QVERIFY(thread.wait(10000));
    QTRY_COMPARE(panel->getModel()->rowCount(), 1);
    QCOMPARE(panel->getModel()->index(0).data(pdf::PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("From another connection"));

    // A bookmark of another file is not shown
    BookmarkWriterThread otherThread(fixture.context->getDatabase(), QDir(fixture.folder()).absoluteFilePath(QStringLiteral("unrelated.pdf")));
    otherThread.start();
    QVERIFY(otherThread.wait(10000));
    QTest::qWait(200);
    QCOMPARE(panel->getModel()->rowCount(), 1);
}

void AppDocumentPanelsTest::bookmarksRenameMoveRemove()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("simple.pdf"), 6));
    pdf::PDFAppBookmarksPanel* panel = PanelsTestHelper::panel<pdf::PDFAppBookmarksPanel>(tab, QStringLiteral("bookmarks"));
    for (const int page : { 1, 3, 5 })
    {
        tab->getView()->goToPage(page);
        fixture.settle();
        tab->executeCommand(pdf::PDFAppCommands::addBookmark());
    }
    QTRY_COMPARE(panel->getModel()->rowCount(), 3);

    // Context menu of a personal bookmark: Go to Page, Rename…, Move Up, Move Down, Remove
    QPointer<QMenu> menu = panel->createContextMenu(0);
    QVERIFY(PanelsTestHelper::findAction(menu, QStringLiteral("renameBookmark")));
    QVERIFY(!PanelsTestHelper::findAction(menu, QStringLiteral("moveBookmarkUp"))->isEnabled());
    QVERIFY(PanelsTestHelper::findAction(menu, QStringLiteral("moveBookmarkDown"))->isEnabled());
    QVERIFY(PanelsTestHelper::findAction(menu, QStringLiteral("removeBookmark"))->property("destructive").toBool());
    PanelsTestHelper::findAction(menu, QStringLiteral("moveBookmarkDown"))->trigger();
    delete menu;
    QTRY_COMPARE(panel->getModel()->getItem(0)->page, pdf::PDFInteger(3));
    QCOMPARE(panel->getModel()->getItem(1)->page, pdf::PDFInteger(1));

    menu = panel->createContextMenu(1);
    PanelsTestHelper::findAction(menu, QStringLiteral("moveBookmarkUp"))->trigger();
    delete menu;
    QTRY_COMPARE(panel->getModel()->getItem(0)->page, pdf::PDFInteger(1));

    // Rename (F2): the dialog writes the title
    panel->getListView()->setCurrentIndex(panel->getModel()->index(2));
    QTest::keyClick(panel->getListView(), Qt::Key_F2);
    fixture.settle();
    pdf::PDFAppRenameBookmarkDialog* dialog = qobject_cast<pdf::PDFAppRenameBookmarkDialog*>(PanelsTestHelper::findMessageBox(QStringLiteral("renameBookmarkDialog")));
    QVERIFY(dialog);
    dialog->getNameField()->setText(QStringLiteral("My page"));
    dialog->getActionButton()->click();
    QTRY_COMPARE(panel->getModel()->index(2).data(pdf::PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("My page"));

    // Remove (Delete)
    panel->getListView()->setCurrentIndex(panel->getModel()->index(0));
    QTest::keyClick(panel->getListView(), Qt::Key_Delete);
    QTRY_COMPARE(panel->getModel()->rowCount(), 2);

    // The menu triggers after the panel has changed are safe
    menu = panel->createContextMenu(1);
    QAction* remove = PanelsTestHelper::findAction(menu, QStringLiteral("removeBookmark"));
    panel->reload();
    remove->trigger();
    delete menu;
    QTRY_COMPARE(panel->getModel()->rowCount(), 1);
}

void AppDocumentPanelsTest::bookmarksMenuAfterReload()
{
    // The context menu does not block: another instance adds a bookmark while it is
    // open, the rows are reloaded, the action works on the bookmark of the menu
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("menu.pdf"), 6));
    pdf::PDFAppBookmarksPanel* panel = PanelsTestHelper::panel<pdf::PDFAppBookmarksPanel>(tab, QStringLiteral("bookmarks"));
    QVERIFY(panel);
    for (const int page : { 1, 3, 5 })
    {
        tab->getView()->goToPage(page);
        fixture.settle();
        tab->executeCommand(pdf::PDFAppCommands::addBookmark());
    }
    QTRY_COMPARE(panel->getModel()->rowCount(), 3);

    const QString filePath = tab->getDocument()->getFilePath();
    pdf::PDFBookmarkRepository repository(fixture.context->getDatabase());

    QPointer<QMenu> menu = panel->createContextMenu(1);
    QVERIFY(menu);
    QVERIFY(!repository.addBookmark(filePath, 0, QStringLiteral("Other instance")).isError());
    panel->reload();
    QCOMPARE(panel->getModel()->rowCount(), 4);
    QCOMPARE(panel->getModel()->getItem(1)->page, pdf::PDFInteger(1));
    PanelsTestHelper::findAction(menu, QStringLiteral("removeBookmark"))->trigger();
    delete menu;
    QTRY_COMPARE(panel->getModel()->rowCount(), 3);
    std::vector<pdf::PDFInteger> pages;
    for (const pdf::PDFAppBookmarkItem& item : panel->getModel()->getItems())
    {
        pages.push_back(item.page);
    }
    QCOMPARE(pages, std::vector<pdf::PDFInteger>({ 0, 1, 5 }));

    // Go to Page of the menu goes to the page of its bookmark
    menu = panel->createContextMenu(2);
    QVERIFY(!repository.addBookmark(filePath, 2, QStringLiteral("Another")).isError());
    panel->reload();
    tab->getView()->goToPage(0);
    fixture.settle();
    QCOMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(0));
    PanelsTestHelper::findAction(menu, QStringLiteral("goToBookmark"))->trigger();
    delete menu;
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(5));

    // The bookmark of the menu removed elsewhere: the action does nothing
    menu = panel->createContextMenu(0);
    const qint64 removedId = panel->getModel()->getItem(0)->id;
    QVERIFY(!repository.removeBookmark(removedId).isError());
    panel->reload();
    const int rows = panel->getModel()->rowCount();
    PanelsTestHelper::findAction(menu, QStringLiteral("removeBookmark"))->trigger();
    delete menu;
    fixture.settle();
    QCOMPARE(panel->getModel()->rowCount(), rows);
}

void AppDocumentPanelsTest::bookmarksEncryptedTitle()
{
    // O18: nothing generated from the content of an encrypted document is written
    // to the database - its bookmark has no title of its outline; the bookmarks
    // generated from the outline are never stored; a title of the user is stored
    pdftest::AppDocumentFixture fixture;
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::bookmarksAutoGenerate(), true).isError());

    // The control: a plain document gets the title of its outline
    pdf::PDFAppDocumentTab* plainTab = fixture.open(PanelsTestHelper::sharedPageOutline(fixture.folder(), false));
    QVERIFY(plainTab);
    plainTab->getView()->goToPage(2);
    fixture.settle();
    QVERIFY(plainTab->executeCommand(pdf::PDFAppCommands::addBookmark()));
    const std::vector<pdf::PDFBookmark> plainRows = pdf::PDFBookmarkRepository(fixture.context->getDatabase()).getBookmarks(plainTab->getDocument()->getFilePath());
    QCOMPARE(plainRows.size(), size_t(1));
    QCOMPARE(plainRows.front().title, QStringLiteral("Chapter of page 3"));

    const QString path = PanelsTestHelper::sharedPageOutline(fixture.folder(), true);
    pdf::PDFAppDocumentTab* tab = fixture.open(path);
    QVERIFY(tab);
    QCOMPARE(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);
    QVERIFY(tab->getLoader()->setPassword(pdftest::AppDocumentSamples::getUserPassword()));
    QTRY_VERIFY(tab->getDocument()->isReady());
    QVERIFY(tab->getDocument()->isPasswordProtected());

    // The generated bookmarks are shown, but not stored
    QVERIFY(!pdf::PDFAppBookmarks::getItems(fixture.context.get(), tab->getDocument()).empty());
    QVERIFY(pdf::PDFBookmarkRepository(fixture.context->getDatabase()).getBookmarks(tab->getDocument()->getFilePath()).empty());

    tab->getView()->goToPage(2);
    fixture.settle();
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::addBookmark()));
    std::vector<pdf::PDFBookmark> rows = pdf::PDFBookmarkRepository(fixture.context->getDatabase()).getBookmarks(tab->getDocument()->getFilePath());
    QCOMPARE(rows.size(), size_t(1));
    QCOMPARE(rows.front().page, qint64(2));
    QVERIFY(rows.front().title.isEmpty());

    // The whole database has no title of the encrypted outline
    pdf::PDFDatabaseStatement statement(fixture.context->getDatabase()->getConnection(), "SELECT COUNT(*) FROM bookmark WHERE title LIKE '%of page%'");
    QVERIFY(statement.next());
    QCOMPARE(statement.getInt64(0), qint64(1));

    // A title the user types is stored
    QVERIFY(!pdf::PDFBookmarkRepository(fixture.context->getDatabase()).renameBookmark(rows.front().id, QStringLiteral("My own title")).isError());
    rows = pdf::PDFBookmarkRepository(fixture.context->getDatabase()).getBookmarks(tab->getDocument()->getFilePath());
    QCOMPARE(rows.front().title, QStringLiteral("My own title"));
}

void AppDocumentPanelsTest::notes()
{
    pdftest::AppDocumentFixture fixture;
    const QString path = PanelsTestHelper::notes(fixture.folder());
    QVERIFY(!path.isEmpty());
    pdf::PDFAppDocumentTab* tab = fixture.open(path);
    QVERIFY(PanelsTestHelper::sidebar(tab)->isTabVisible(QStringLiteral("notes")));
    pdf::PDFAppNotesPanel* notes = PanelsTestHelper::panel<pdf::PDFAppNotesPanel>(tab, QStringLiteral("notes"));
    QVERIFY(notes);

    // 195:3910: captions of the pages and the notes of each page
    pdf::PDFAppNotesModel* model = notes->getModel();
    QCOMPARE(model->getNoteCount(), 4);
    QCOMPARE(notes->getSubtitle(), QStringLiteral("4 notes on 2 pages"));
    QCOMPARE(model->rowCount(), 6);
    QVERIFY(model->index(0).data(pdf::PDFAppNotesModel::CaptionRole).toBool());
    QCOMPARE(model->index(0).data().toString(), QStringLiteral("Page 1"));
    QCOMPARE(model->index(1).data().toString(), QStringLiteral("Jakub Melka"));
    QCOMPARE(model->index(1).data(pdf::PDFComponentRoles::TextRole).toString(), QStringLiteral("Add the source of this statistic."));
    QCOMPARE(model->index(1).data(pdf::PDFComponentRoles::IconNameRole).toString(), QStringLiteral("message-square"));
    QCOMPARE(model->index(2).data(pdf::PDFComponentRoles::TextRole).toString(), QStringLiteral("Check these numbers against the report."));
    QCOMPARE(model->index(3).data().toString(), QStringLiteral("Page 3"));
    QCOMPARE(model->index(5).data(pdf::PDFComponentRoles::IconNameRole).toString(), QStringLiteral("highlighter"));
    QCOMPARE(model->index(5).data(pdf::PDFComponentRoles::HueRole).toInt(), int(pdf::PDFAccentHue::Amber));
    QVERIFY(!(model->flags(model->index(0)) & Qt::ItemIsSelectable));
    QVERIFY(model->flags(model->index(1)) & Qt::ItemIsSelectable);

    // A click goes to the page of the note; a caption does nothing
    notes->activateRow(4);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));
    notes->activateRow(0);
    notes->activateRow(-1);
    notes->activateRow(100);

    // Mouse and keyboard
    QListView* list = notes->getListView();
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualRect(model->index(1)).center());
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(0));
    list->setCurrentIndex(model->index(5));
    QTest::keyClick(list, Qt::Key_Enter);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));

    // The caption row has its own height
    QStyleOptionViewItem option;
    option.rect = QRect(0, 0, 276, 30);
    pdf::PDFAppNotesDelegate delegate(nullptr);
    QVERIFY(delegate.sizeHint(option, model->index(0)).height() < delegate.sizeHint(option, model->index(1)).height());

    // Badges of every type
    for (int type = int(pdf::AnnotationType::Invalid); type <= int(pdf::AnnotationType::Unknown); ++type)
    {
        QString icon;
        pdf::PDFAccentHue hue = pdf::PDFAccentHue::Neutral;
        pdf::PDFAppNotes::getBadge(pdf::AnnotationType(type), false, &icon, &hue);
        QVERIFY(!icon.isEmpty());
    }
    QString icon;
    pdf::PDFAccentHue hue = pdf::PDFAccentHue::Blue;
    pdf::PDFAppNotes::getBadge(pdf::AnnotationType::Text, true, &icon, &hue);
    QCOMPARE(icon, QStringLiteral("corner-down-right"));
    QCOMPARE(hue, pdf::PDFAccentHue::Neutral);
}

void AppDocumentPanelsTest::notesFilterAndHostile()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(PanelsTestHelper::notes(fixture.folder()));
    pdf::PDFAppNotesPanel* notes = PanelsTestHelper::panel<pdf::PDFAppNotesPanel>(tab, QStringLiteral("notes"));
    QVERIFY(notes);
    pdf::PDFAppNotesModel* model = notes->getModel();

    notes->getSearchField()->setText(QStringLiteral("jane"));
    QCOMPARE(model->rowCount(), 4);
    notes->getSearchField()->setText(QStringLiteral("CHART"));
    QCOMPARE(model->rowCount(), 2);
    notes->getSearchField()->setText(QStringLiteral("nothing at all"));
    QCOMPARE(model->rowCount(), 0);
    notes->getSearchField()->setText(QString(5000, QChar(u'x')));
    notes->getSearchField()->clear();
    QCOMPARE(model->rowCount(), 6);

    // Dates
    const QDate today(2026, 10, 22);
    QVERIFY(pdf::PDFAppNotes::formatDate(QDateTime(), today).isEmpty());
    QVERIFY(!pdf::PDFAppNotes::formatDate(QDateTime(QDate(2026, 9, 28), QTime(10, 0)), today).contains(QStringLiteral("2026")));
    QVERIFY(pdf::PDFAppNotes::formatDate(QDateTime(QDate(2024, 9, 28), QTime(10, 0)), today).contains(QStringLiteral("2024")));
    {
        pdftest::AppSystemLocaleGuard guard(pdftest::AppSystemLocaleGuard::czech());
        QCOMPARE(pdf::PDFAppNotes::formatDate(QDateTime(QDate(2026, 9, 28), QTime(10, 0)), today), QStringLiteral("Sep 28"));
        QCOMPARE(pdf::PDFAppNotes::formatDate(QDateTime(QDate(2024, 9, 28), QTime(10, 0)), today), QStringLiteral("Sep 28, 2024"));
    }
    QVERIFY(pdf::PDFAppNotes::collect(nullptr).empty());
    QVERIFY(!pdf::PDFAppNotes::hasNotes(nullptr));
    QVERIFY(!model->getNote(0));
    QVERIFY(model->getNote(1));
    QVERIFY(!model->data(model->index(100), Qt::DisplayRole).isValid());

    // A limit of the notes
    QCOMPARE(pdf::PDFAppNotes::collect(tab->getDocument()->getDocument().data(), 2).size(), size_t(2));
}

void AppDocumentPanelsTest::deletionFromOwnSignals_data()
{
    QTest::addColumn<QString>("signal");
    QTest::addColumn<bool>("deleteWindow");
    // A thumbnail clicked by the mouse: the panel reacts to the signals of the
    // selection model and of the list view of Qt from the event loop, so the view
    // moves (and the title changes) outside of QAbstractItemView::mousePressEvent
    // The page for the user (displayedPageChanged of the view): the right page of a
    // row of two pages clicked (setSelectedPages of the panel), the chosen page left
    // by a navigation (the sync of the panel inside of currentPageChanged)
    for (const char* name : { "panelChanged", "thumbnailsScrolled", "rotateFromMenu", "toolFromMenu", "thumbnailClicked", "thumbnailSelected", "rightPageChosen", "chosenPageLeft" })
    {
        QTest::newRow(QStringLiteral("%1-tab").arg(QLatin1String(name)).toLatin1().constData()) << QString::fromLatin1(name) << false;
        QTest::newRow(QStringLiteral("%1-window").arg(QLatin1String(name)).toLatin1().constData()) << QString::fromLatin1(name) << true;
    }
}

void AppDocumentPanelsTest::deletionFromOwnSignals()
{
    // The application deletes the tab (or the window) synchronously from a signal
    // of the sidebar, of the view (a click on a thumbnail moves the view) or of the
    // document (Rotate of the context menu of the thumbnails), from the navigation
    // of a page tool of the menu, and while the thumbnails of a scrolled list are
    // being compiled (valgrind finds the reads)
    QFETCH(QString, signal);
    QFETCH(bool, deleteWindow);

    pdftest::AppDocumentFixture fixture;
    QPointer<pdf::PDFAppMainWindow> window = fixture.window;
    const bool isLarge = signal == QStringLiteral("thumbnailsScrolled");
    // 400 pages are enough for a list scrolled far from its start; 2000 pages took
    // almost the whole time limit of QtTest under valgrind (the sample and its opening)
    QPointer<pdf::PDFAppDocumentTab> tab = fixture.open(isLarge ? pdftest::AppDocumentSamples::large(fixture.folder(), 400) : pdftest::AppDocumentSamples::outline(fixture.folder()));
    QVERIFY(tab);
    QObject receiver;
    bool isDeleted = false;
    auto deleteNow = [&isDeleted, &tab, &window, deleteWindow]()
    {
        if (isDeleted)
        {
            return;
        }
        isDeleted = true;
        if (deleteWindow)
        {
            pdftest::AppDocumentFixture::deleteNow(window.data());
        }
        else
        {
            pdftest::AppDocumentFixture::deleteNow(tab.data());
        }
    };

    pdf::PDFAppDocumentSidebar* bar = PanelsTestHelper::sidebar(tab);
    QVERIFY(bar);
    pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
    QVERIFY(thumbnails);
    fixture.settle();

    if (signal == QStringLiteral("panelChanged"))
    {
        connect(bar, &pdf::PDFAppDocumentSidebar::currentPanelChanged, &receiver, deleteNow);
        bar->showPanel(QStringLiteral("outline"));
    }
    else if (signal == QStringLiteral("thumbnailsScrolled"))
    {
        // Pages of the middle of the document are compiled for the visible rows
        pdf::PDFAppThumbnailListView* list = thumbnails->getListView();
        list->scrollTo(thumbnails->getModel()->index(200, 0));
        QTest::qWait(20);
        list->scrollTo(thumbnails->getModel()->index(300, 0));
        deleteNow();
    }
    else if (signal == QStringLiteral("rotateFromMenu") || signal == QStringLiteral("toolFromMenu"))
    {
        thumbnails->selectPages({ 0, 1 });
        QMenu* menu = thumbnails->createContextMenu();
        QVERIFY(menu);
        QAction* found = nullptr;
        for (QAction* action : menu->actions())
        {
            const QString text = action->text();
            if ((signal == QStringLiteral("rotateFromMenu") && text.contains(QStringLiteral("Rotate"))) ||
                (signal == QStringLiteral("toolFromMenu") && text.contains(QStringLiteral("Extract"))))
            {
                found = action;
                break;
            }
        }
        QVERIFY(found);
        if (signal == QStringLiteral("rotateFromMenu"))
        {
            connect(tab->getDocument(), &pdf::PDFAppDocument::documentChanged, &receiver, deleteNow);
        }
        else
        {
            connect(fixture.window->getNavigator(), &pdf::PDFAppNavigator::navigated, &receiver, deleteNow);
        }
        found->trigger();
    }
    else if (signal == QStringLiteral("thumbnailClicked") || signal == QStringLiteral("thumbnailSelected"))
    {
        pdf::PDFAppThumbnailListView* list = thumbnails->getListView();
        const QModelIndex index = thumbnails->getModel()->index(2, 0);
        list->scrollTo(index);
        fixture.settle();
        if (signal == QStringLiteral("thumbnailClicked"))
        {
            connect(tab->getView(), &pdf::PDFAppDocumentView::currentPageChanged, &receiver, deleteNow);
        }
        else
        {
            connect(thumbnails, &pdf::PDFAppDocumentPanel::titleChanged, &receiver, deleteNow);
        }
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualRect(index).center());
    }
    else if (signal == QStringLiteral("rightPageChosen") || signal == QStringLiteral("chosenPageLeft"))
    {
        // Rows (0, 1), (2, 3), (4) of the 5 pages, twice as large as Fit width has them: a page leaves the window with
        // its row
        pdf::PDFAppDocumentView* view = tab->getView();
        view->setViewLayout(pdf::PDFAppViewLayout::TwoColumns);
        view->setZoom(2.0 * view->getZoom());
        fixture.settle();
        const bool isLeft = signal == QStringLiteral("chosenPageLeft");
        if (isLeft)
        {
            PanelsTestHelper::clickThumbnail(thumbnails, 3);
            QTRY_COMPARE(view->getDisplayedPageIndex(), pdf::PDFInteger(3));
            QCOMPARE(view->getCurrentPageIndex(), pdf::PDFInteger(2));
        }
        else
        {
            view->goToPage(0);
            fixture.settle();
        }
        connect(view, &pdf::PDFAppDocumentView::displayedPageChanged, &receiver, deleteNow);
        if (isLeft)
        {
            view->goToPage(4);
        }
        else
        {
            PanelsTestHelper::clickThumbnail(thumbnails, 1);
        }
    }

    QTRY_VERIFY_WITH_TIMEOUT(isDeleted, 30000);
    fixture.settle();
    // The compilations of the deleted tab end (valgrind runs the threads one after
    // another, so they may take long): nothing of them may be left running
    QVERIFY(QThreadPool::globalInstance()->waitForDone(600000));
    QTest::qWait(50);
    fixture.settle();
    QVERIFY(deleteWindow ? !window : !tab);
    if (!deleteWindow)
    {
        QVERIFY(window);
        QVERIFY(fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("After.pdf"), 1)));
    }
}

void AppDocumentPanelsTest::itemViewSignalsFromEventLoop()
{
    // Qt reads a view and its selection model after their own signals (clicked, activated, currentChanged): a panel,
    // whose reaction runs code of the application (the page of the view with its signals, a dialog), reacts from the
    // event loop - a slot of such a signal of the application may delete the tab with the view (CLAUDE.md, lifetime)

    // The relay: from the event loop in the order of Qt, every click with its item, a change of the state once; no click
    // of an item, which went meanwhile
    {
        QStringListModel model({ QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") });
        QListView list;
        list.setModel(&model);
        QObject receiver;
        pdf::PDFAppItemViewSignalRelay* relay = new pdf::PDFAppItemViewSignalRelay(&list, &receiver);
        QSignalSpy clicked(relay, &pdf::PDFAppItemViewSignalRelay::clicked);
        QSignalSpy activated(relay, &pdf::PDFAppItemViewSignalRelay::activated);
        QSignalSpy current(relay, &pdf::PDFAppItemViewSignalRelay::currentChanged);
        QSignalSpy selection(relay, &pdf::PDFAppItemViewSignalRelay::selectionChanged);
        Q_EMIT list.clicked(model.index(0));
        Q_EMIT list.clicked(model.index(1));
        Q_EMIT list.activated(model.index(2));
        list.selectionModel()->setCurrentIndex(model.index(2), QItemSelectionModel::ClearAndSelect);
        list.selectionModel()->setCurrentIndex(model.index(1), QItemSelectionModel::ClearAndSelect);
        QCOMPARE(clicked.count(), 0);
        QCOMPARE(activated.count(), 0);
        QCOMPARE(current.count(), 0);
        QCOMPARE(selection.count(), 0);
        pdftest::AppDocumentFixture::settle();
        QCOMPARE(clicked.count(), 2);
        QCOMPARE(clicked.at(0).front().value<QModelIndex>().row(), 0);
        QCOMPARE(clicked.at(1).front().value<QModelIndex>().row(), 1);
        QCOMPARE(activated.count(), 1);
        QCOMPARE(activated.front().front().value<QModelIndex>().row(), 2);
        QCOMPARE(current.count(), 1);
        QCOMPARE(selection.count(), 1);

        Q_EMIT list.clicked(model.index(2));
        QVERIFY(model.removeRows(2, 1));
        pdftest::AppDocumentFixture::settle();
        QCOMPARE(clicked.count(), 2);
    }

    pdftest::AppDocumentFixture fixture;

    // Bookmarks: the page of a bookmark (currentPageChanged of the view is no signal inside of clicked)
    {
        pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::outline(fixture.folder()));
        pdf::PDFAppBookmarksPanel* panel = PanelsTestHelper::panel<pdf::PDFAppBookmarksPanel>(tab, QStringLiteral("bookmarks"));
        QVERIFY(panel);
        tab->getView()->goToPage(2);
        fixture.settle();
        panel->getAddButton()->click();
        QTRY_COMPARE(panel->getModel()->rowCount(), 1);
        tab->getView()->goToPage(0);
        fixture.settle();
        QSignalSpy pageSpy(tab->getView(), &pdf::PDFAppDocumentView::currentPageChanged);
        Q_EMIT panel->getListView()->clicked(panel->getModel()->index(0));
        QCOMPARE(pageSpy.count(), 0);
        QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));
        QVERIFY(pageSpy.count() > 0);
    }

    // Notes: the page of a note
    {
        pdf::PDFAppDocumentTab* tab = fixture.open(PanelsTestHelper::notes(fixture.folder()));
        pdf::PDFAppNotesPanel* notes = PanelsTestHelper::panel<pdf::PDFAppNotesPanel>(tab, QStringLiteral("notes"));
        QVERIFY(notes);
        fixture.settle();
        QCOMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(0));
        QSignalSpy pageSpy(tab->getView(), &pdf::PDFAppDocumentView::currentPageChanged);
        Q_EMIT notes->getListView()->clicked(notes->getModel()->index(4));
        QCOMPARE(pageSpy.count(), 0);
        QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));
    }

    // Outline: a click and an activation (Enter) go to the page of the item
    {
        pdf::PDFAppDocumentTab* tab = fixture.open(PanelsTestHelper::sharedPageOutline(fixture.folder(), false));
        pdf::PDFAppOutlinePanel* outline = PanelsTestHelper::panel<pdf::PDFAppOutlinePanel>(tab, QStringLiteral("outline"));
        QVERIFY(outline);
        fixture.settle();
        QAbstractItemModel* model = outline->getViewModel();
        QSignalSpy pageSpy(tab->getView(), &pdf::PDFAppDocumentView::currentPageChanged);
        Q_EMIT outline->getTreeView()->clicked(model->index(5, 0));
        QCOMPARE(pageSpy.count(), 0);
        QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));
        pageSpy.clear();
        Q_EMIT outline->getTreeView()->activated(model->index(2, 0));
        QCOMPARE(pageSpy.count(), 0);
        QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(1));
    }

    // Attachments: the save dialog of another file than a PDF (a dialog of the system)
    {
        pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
        pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
        QVERIFY(attachments);
        fixture.settle();
        int dialogCount = 0;
        pdf::PDFAppPanelFileDialogs::setSaveHandler([&dialogCount](QWidget*, const QString&, const QString&, const QString&) { ++dialogCount; return QString(); });
        Q_EMIT attachments->getListView()->clicked(attachments->getListView()->model()->index(1, 0));
        QCOMPARE(dialogCount, 0);
        fixture.settle();
        QCOMPARE(dialogCount, 1);
        PanelsTestHelper::restoreHandlers();
    }
}

void AppDocumentPanelsTest::deletionMatrix()
{
    // Each panel shown, then the view, the sidebar or the tab / window deleted
    // (regression: a destroyed panel notified the half-destroyed sidebar)
    const QStringList ids = { QStringLiteral("thumbnails"), QStringLiteral("outline"), QStringLiteral("layers"), QStringLiteral("attachments"),
                              QStringLiteral("bookmarks"), QStringLiteral("notes") };
    for (const QString& id : ids)
    {
        for (int order = 0; order < 4; ++order)
        {
            pdftest::AppDocumentFixture fixture;
            const QString path = id == QStringLiteral("outline") ? pdftest::AppDocumentSamples::outline(fixture.folder())
                                                                 : (id == QStringLiteral("layers") ? pdftest::AppDocumentSamples::layers(fixture.folder())
                                                                                                   : pdftest::AppDocumentSamples::attachments(fixture.folder()));
            if (order < 2)
            {
                QPointer<pdf::PDFAppDocumentView> view = new pdf::PDFAppDocumentView(fixture.context.get());
                QPointer<pdf::PDFAppDocument> document = new pdf::PDFAppDocument(fixture.context.get(), nullptr);
                QVERIFY(PanelsTestHelper::load(document, path));
                view->setDocument(document);
                view->show();
                QVERIFY2(view->getSidebar()->showPanel(id), qPrintable(id));
                fixture.settle();
                if (order == 0)
                {
                    pdftest::AppDocumentFixture::deleteNow(view.data());
                    delete document.data();
                }
                else
                {
                    delete view->getSidebar();
                    fixture.settle();
                    delete document.data();
                    pdftest::AppDocumentFixture::deleteNow(view.data());
                }
            }
            else
            {
                pdf::PDFAppDocumentTab* tab = fixture.open(path);
                QVERIFY(tab);
                QVERIFY2(PanelsTestHelper::sidebar(tab)->showPanel(id), qPrintable(id));
                fixture.settle();
                if (order == 2)
                {
                    fixture.window->closeTab(tab);
                }
                else
                {
                    pdftest::AppDocumentFixture::deleteNow(fixture.window.data());
                }
            }
            fixture.settle();
        }
    }

    // The window deleted with a panel menu, a rename dialog and a running write
    {
        pdftest::AppDocumentFixture fixture;
        pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
        pdf::PDFAppBookmarksPanel* bookmarks = PanelsTestHelper::panel<pdf::PDFAppBookmarksPanel>(tab, QStringLiteral("bookmarks"));
        tab->executeCommand(pdf::PDFAppCommands::addBookmark());
        QTRY_COMPARE(bookmarks->getModel()->rowCount(), 1);
        QMenu* menu = bookmarks->createContextMenu(0);
        menu->popup(QPoint(100, 100));
        bookmarks->renameBookmark(0);
        pdf::PDFAppAttachmentsPanel* attachments = PanelsTestHelper::panel<pdf::PDFAppAttachmentsPanel>(tab, QStringLiteral("attachments"));
        pdf::PDFAppPanelFileDialogs::setSaveHandler([&](QWidget*, const QString&, const QString&, const QString&) { return fixture.path(QStringLiteral("x.txt")); });
        attachments->saveAttachment(0);
        pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(tab, QStringLiteral("thumbnails"));
        thumbnails->createContextMenu()->popup(QPoint(100, 100));
        pdftest::AppDocumentFixture::deleteNow(fixture.window.data());
        fixture.settle();
    }

    // Panels deleted by the application one by one, the sidebar survives
    {
        pdftest::AppDocumentFixture fixture;
        pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::attachments(fixture.folder()));
        pdf::PDFAppDocumentSidebar* sidebar = PanelsTestHelper::sidebar(tab);
        for (const QString& id : { QStringLiteral("thumbnails"), QStringLiteral("attachments"), QStringLiteral("bookmarks"), QStringLiteral("notes") })
        {
            QVERIFY(sidebar->showPanel(id));
            fixture.settle();
            delete sidebar->findPanel(id);
            fixture.settle();
            QVERIFY(!sidebar->findPanel(id));
            QVERIFY(sidebar->showPanel(id));
            fixture.settle();
        }

        // The document changed under every panel (rotate = Reset), the undo
        tab->executeCommand(pdf::PDFAppCommands::rotatePagesRight());
        fixture.settle();
        tab->executeCommand(pdf::PDFAppCommands::undo());
        fixture.settle();

        // The tab closed with every panel created
        fixture.window->closeTab(tab);
        fixture.settle();
    }

    // The document deleted under the panels of a standalone view (deleted at the end of the block on purpose)
    {
        pdftest::AppDocumentFixture fixture;
        std::unique_ptr<pdf::PDFAppDocumentView, pdftest::AppDocumentFixture::DeleteNow> view(new pdf::PDFAppDocumentView(fixture.context.get()));
        pdf::PDFAppDocument* document = new pdf::PDFAppDocument(fixture.context.get(), nullptr);
        QVERIFY(PanelsTestHelper::load(document, pdftest::AppDocumentSamples::attachments(fixture.folder())));
        view->setDocument(document);
        view->show();
        for (const QString& id : { QStringLiteral("thumbnails"), QStringLiteral("attachments"), QStringLiteral("bookmarks"), QStringLiteral("notes"), QStringLiteral("outline"),
                                   QStringLiteral("layers") })
        {
            view->getSidebar()->showPanel(id);
            fixture.settle();
        }

        // The document deleted at once on purpose; the reaction of the panels runs outside of the scope
        pdftest::AppDocumentFixture::deleteNow(document);
        fixture.settle();
        for (const QString& id : { QStringLiteral("thumbnails"), QStringLiteral("attachments"), QStringLiteral("bookmarks"), QStringLiteral("notes") })
        {
            QVERIFY(view->getSidebar()->findPanel(id));
        }
        QCOMPARE(qobject_cast<pdf::PDFAppThumbnailsPanel*>(view->getSidebar()->findPanel(QStringLiteral("thumbnails")))->getModel()->rowCount(), 0);
    }

    // Layers and outline with the document deleted (a standalone view, deleted at the end of the block on purpose)
    {
        pdftest::AppDocumentFixture fixture;
        std::unique_ptr<pdf::PDFAppDocumentView, pdftest::AppDocumentFixture::DeleteNow> view(new pdf::PDFAppDocumentView(fixture.context.get()));
        pdf::PDFAppDocument* document = new pdf::PDFAppDocument(fixture.context.get(), nullptr);
        QVERIFY(PanelsTestHelper::load(document, pdftest::AppDocumentSamples::layers(fixture.folder())));
        view->setDocument(document);
        QVERIFY(view->getSidebar()->showPanel(QStringLiteral("layers")));
        pdf::PDFAppLayersPanel* layers = qobject_cast<pdf::PDFAppLayersPanel*>(view->getSidebar()->findPanel(QStringLiteral("layers")));
        QCOMPARE(layers->getLayerCount(), 2);
        pdftest::AppDocumentFixture::deleteNow(document);
        fixture.settle();
        QCOMPARE(layers->getLayerCount(), 0);
        QCOMPARE(layers->getModel()->rowCount(QModelIndex()), 0);
    }
}

void AppDocumentPanelsTest::screenshots()
{
    const QString folder = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
    if (folder.isEmpty())
    {
        QSKIP("PDF4QT_APP_SCREENSHOTS is not set");
    }
    QDir().mkpath(folder);

    struct Shot
    {
        QString name;
        QSize size;
        Qt::LayoutDirection direction;
    };
    const std::vector<Shot> shots = { { QStringLiteral(""), QSize(1440, 960), Qt::LeftToRight }, { QStringLiteral("-720"), QSize(720, 480), Qt::LeftToRight },
                                      { QStringLiteral("-rtl"), QSize(1440, 960), Qt::RightToLeft } };
    for (const Shot& shot : shots)
    {
        for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
        {
            pdftest::AppDocumentFixture fixture(shot.size);
            QApplication::setLayoutDirection(shot.direction);
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            const QString notesPath = PanelsTestHelper::notes(fixture.folder());
            const QString attachmentsPath = PanelsTestHelper::attachments(fixture.folder(), QStringLiteral("files.pdf"),
                                                                          { QStringLiteral("budget-2026.xlsx"), QStringLiteral("survey-raw-data.csv"), QStringLiteral("site-photo.jpg") });
            const QString theme = scheme == pdf::PDFThemeColors::Scheme::Dark ? QStringLiteral("dark") : QStringLiteral("light");

            pdf::PDFAppDocumentTab* outlineTab = fixture.open(pdftest::AppDocumentSamples::outline(fixture.folder()));
            outlineTab->getView()->goToPage(2);
            outlineTab->executeCommand(pdf::PDFAppCommands::addBookmark());
            outlineTab->getView()->goToPage(4);
            outlineTab->executeCommand(pdf::PDFAppCommands::addBookmark());
            fixture.context->getSettings().setValue(pdf::PDFSettingKeys::bookmarksAutoGenerate(), true);
            fixture.settle();

            const std::vector<std::pair<pdf::PDFAppDocumentTab*, QString>> panels =
            {
                { outlineTab, QStringLiteral("thumbnails") }, { outlineTab, QStringLiteral("outline") }, { outlineTab, QStringLiteral("bookmarks") },
                { fixture.open(pdftest::AppDocumentSamples::layers(fixture.folder())), QStringLiteral("layers") },
                { fixture.open(attachmentsPath), QStringLiteral("attachments") },
                { fixture.open(notesPath), QStringLiteral("notes") }
            };
            for (const auto& item : panels)
            {
                fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::document(item.first->getDocumentId()));
                fixture.settle();
                PanelsTestHelper::sidebar(item.first)->showPanel(item.second);
                fixture.settle();
                QTest::qWait(500);
                fixture.settle();
                for (const qreal ratio : { 1.0, 2.0 })
                {
                    pdf::PDFAppDocumentSidebar* sidebar = PanelsTestHelper::sidebar(item.first);
                    QPixmap pixmap(sidebar->size() * ratio);
                    pixmap.setDevicePixelRatio(ratio);
                    sidebar->render(&pixmap);
                    pixmap.save(QDir(folder).filePath(QStringLiteral("sidebar-%1-%2%3@%4x.png").arg(item.second, theme, shot.name).arg(int(ratio))));
                }
                fixture.window->grab().save(QDir(folder).filePath(QStringLiteral("window-%1-%2%3.png").arg(item.second, theme, shot.name)));
            }

            // The context menu of the thumbnails (266:12502)
            pdf::PDFAppThumbnailsPanel* thumbnails = PanelsTestHelper::panel<pdf::PDFAppThumbnailsPanel>(outlineTab, QStringLiteral("thumbnails"));
            fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::document(outlineTab->getDocumentId()));
            fixture.settle();
            thumbnails->selectPages({ 1, 2, 3 });
            QMenu* menu = thumbnails->createContextMenu();
            menu->popup(thumbnails->mapToGlobal(QPoint(100, 200)));
            fixture.settle();
            menu->grab().save(QDir(folder).filePath(QStringLiteral("thumbnails-menu-%1%2.png").arg(theme, shot.name)));
            fixture.window->grab().save(QDir(folder).filePath(QStringLiteral("window-thumbnails-selection-%1%2.png").arg(theme, shot.name)));
            menu->close();
            fixture.settle();
        }
    }
    QApplication::setLayoutDirection(Qt::LeftToRight);
}

QTEST_MAIN(AppDocumentPanelsTest)
#include "tst_appdocumentpanelstest.moc"
