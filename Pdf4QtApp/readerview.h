// readerview.h | Pdf4QtApp/readerview.h | rev 1.9.0
#ifndef PDF4QT_READERVIEW_H
#define PDF4QT_READERVIEW_H

#include "pdfdocument.h"

#include <QFutureWatcher>
#include <QMap>
#include <QTimer>
#include <QWidget>

namespace pdf
{
class ReaderFeatures;
class PDFAction;
class PDFCMSManager;
class PDFToolManager;
class PDFWidget;
class PDFWidgetAnnotationManager;
class PDFWidgetFormManager;

/// One read-only document and its canvas. A second document gets a new tab.
class ReaderView final : public QWidget
{
    Q_OBJECT

public:
    explicit ReaderView(QWidget* parent = nullptr);
    ~ReaderView() override;

    /// Returns false with an empty error when the user cancels the password prompt.
    bool load(const QString& fileName, QString* error);

    PDFWidget* widget() const { return m_widget; }
    ReaderFeatures* features() const { return m_features; }
    bool isSelectingText() const;
    PDFDocumentPointer document() const { return m_document; }
    QString fileName() const { return m_fileName; }
    int currentPage() const;
    int pageCount() const;

    bool firstPageOnRightSide() const { return m_firstPageOnRightSide; }
    void setFirstPageOnRightSide(bool enabled) { m_firstPageOnRightSide = enabled; }

    bool isAutoCropPages() const { return m_autoCropPages; }
    void setAutoCropPages(bool enabled);

    void setSelectText(bool enabled);
    void copySelection();
    void followLink(const PDFAction* action);

signals:
    void viewChanged();
    void message(const QString& text);

private:
    void scheduleCrop();
    void analyzeVisiblePage();

    bool m_firstPageOnRightSide = false;
    bool m_autoCropPages = false;
    QTimer m_cropTimer;
    QFutureWatcher<QRectF> m_cropWatcher;
    PDFInteger m_pendingCrop = -1;
    QMap<PDFInteger, QRectF> m_cropBoxes;
    PDFDocumentPointer m_document;
    QString m_fileName;
    PDFCMSManager* m_cms;
    PDFWidget* m_widget;
    PDFWidgetAnnotationManager* m_annotations;
    PDFWidgetFormManager* m_forms;
    PDFToolManager* m_tools;
    ReaderFeatures* m_features;
};

} // namespace pdf

#endif // PDF4QT_READERVIEW_H
