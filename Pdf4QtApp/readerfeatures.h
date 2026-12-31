// readerfeatures.h | Pdf4QtApp/readerfeatures.h | rev 1.7.2
#ifndef READERFEATURES_H
#define READERFEATURES_H

#include "pdfdocument.h"
#include "pdfdocumentdrawinterface.h"
#include "pdfdocumenttextindex.h"

#include <QObject>
#include <QPointer>
#include <memory>

namespace pdf
{

class PDFDrawWidgetProxy;
class PDFWidget;
class ReaderOperation;

class ReaderFeatures final : public QObject, private IDocumentDrawInterface
{
    Q_OBJECT

public:
    explicit ReaderFeatures(PDFWidget* widget);
    ~ReaderFeatures() override;

    void setDocument(const PDFDocumentPointer& document, const QString& filePath = {});
    void find(const QString& text, bool backward = false);
    void print();

Q_SIGNALS:
    void message(const QString& text);

private:
    void showMatch(bool backward);
    void drawPage(QPainter* painter, PDFInteger pageIndex, const PDFPrecompiledPage*,
                  PDFTextLayoutGetter&, const QTransform& matrix, const PDFColorConvertor&,
                  QList<PDFRenderError>&) const override;

    PDFWidget* m_widget;
    QPointer<PDFDrawWidgetProxy> m_proxy;
    PDFDocumentPointer m_document;
    QString m_filePath;
    std::shared_ptr<ReaderOperation> m_search;
    std::shared_ptr<ReaderOperation> m_print;
    std::shared_ptr<const PDFDocumentTextIndex> m_index;
    PDFDocumentTextSearchResult m_matches;
    QString m_query;
    int m_current = -1;
};

} // namespace pdf

#endif // READERFEATURES_H
