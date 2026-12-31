// readerwindow.h | Pdf4QtApp/readerwindow.h | rev 1.9.0
#ifndef PDF4QT_READERWINDOW_H
#define PDF4QT_READERWINDOW_H

#include <QMainWindow>

class QActionGroup;
class QLineEdit;
class QLabel;
class QSpinBox;
class QStackedWidget;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace pdf
{
class PDFDrawWidgetProxy;
class PDFOutlineItem;
class ReaderView;

class ReaderWindow final : public QMainWindow
{
    Q_OBJECT

public:
    explicit ReaderWindow(QWidget* parent = nullptr);
    ~ReaderWindow() override;
    void openFile(const QString& fileName);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    ReaderView* view() const;
    PDFDrawWidgetProxy* proxy() const;
    void chooseFiles();
    void closeTab(int index);
    void activateTab();
    void refresh();
    void search(bool backward);
    void hideSearch();
    const PDFOutlineItem* outlineItem(QTreeWidgetItem* item) const;
    void populateOutline(QTreeWidgetItem* parent);

    QStackedWidget* m_stack;
    QTabWidget* m_tabs;
    QDockWidget* m_sidebar;
    QTreeWidget* m_outline;
    QToolBar* m_bar;
    QToolBar* m_searchBar;
    QLineEdit* m_query;
    QSpinBox* m_page;
    QLabel* m_count;
    QSpinBox* m_zoom;
    QAction* m_select;
    QAction* m_firstPageOnRightSide;
    QAction* m_autoCropPages;
    QAction* m_fullScreen;
    QActionGroup* m_layout;
    QList<QAction*> m_documentActions;
};
} // namespace pdf

#endif
