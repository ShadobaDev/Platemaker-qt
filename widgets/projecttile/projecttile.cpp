#include "projecttile.hpp"

#include <platemaker/infrastructure/thumbnail_cache/thumbnail_cache.hpp>

#include <QFutureWatcher>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace {

const QColor k_warningColour(0xea, 0xb3, 0x08);   // the amber the Input tab's out-of-sync tiles use

/**
 * The fan: up to k_stackPages pages as equal sheets, page 1 on top, each next one a step lower and to the
 * right under it. The sheets are sized from the area, so the fan always fills it and never leaves it; each
 * page covers its sheet and is cut to it (a tall page keeps its top, a wide one its middle). Painted in the
 * widget's own coordinates, so a scaled screen is Qt's business.
 */
class Fan : public QWidget
{
public:
    explicit Fan(QWidget* parent) : QWidget(parent)
    {
        setFixedSize(ProjectTile::k_artWidth, ProjectTile::k_artHeight);
    }

    void setPages(QList<QPixmap> pages)
    {
        m_pages = std::move(pages);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const int   count  = std::max(1, static_cast<int>(m_pages.size()));   // none: one blank sheet
        const qreal sheetW = width() / (1.0 + (count - 1) * ProjectTile::k_stackStepX);
        const qreal sheetH = height() - (count - 1) * ProjectTile::k_stackStepY;
        const qreal stepX  = sheetW * ProjectTile::k_stackStepX;

        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        for (int i = count - 1; i >= 0; --i) {   // the last first, so page 1 lies on top
            // The outline is the sheet filled, the page drawn a pixel inside it: two fills of whole-pixel
            // rectangles round alike on a scaled screen, where a stroked outline rounds apart from the page.
            const QRect sheet(qRound(i * stepX), i * ProjectTile::k_stackStepY, qRound(sheetW), qRound(sheetH));
            const QRect page = sheet.adjusted(k_outline, k_outline, -k_outline, -k_outline);
            painter.fillRect(sheet, palette().color(QPalette::Shadow));
            if (i < m_pages.size())
                painter.drawPixmap(QRectF(page), m_pages[i], cut(m_pages[i].size(), page.size()));
            else
                painter.fillRect(page, palette().color(QPalette::Mid));
        }
    }

private:
    //! The part of a page of @p page size that covers a sheet of @p sheet size: its full width and top for a
    //! page taller than the sheet, its full height and middle for a wider one.
    static QRectF cut(QSizeF page, QSizeF sheet)
    {
        const qreal pageRatio  = page.width() / page.height();
        const qreal sheetRatio = sheet.width() / sheet.height();
        if (pageRatio < sheetRatio)
            return {0, 0, page.width(), page.width() / sheetRatio};
        const qreal w = page.height() * sheetRatio;
        return {(page.width() - w) / 2, 0, w, page.height()};
    }

    static constexpr int k_outline = 1;   //!< The sheet's outline, in pixels.

    QList<QPixmap> m_pages;
};

} // namespace

ProjectTile::ProjectTile(QWidget* parent)
    : QWidget(parent)
    , m_art(new Fan(this))
    , m_name(new QLabel(this))
    , m_facts(new QLabel(this))
{
    setFixedWidth(k_tileWidth);
    // Mouse events go through to the list: it selects, opens and offers the menu.
    setAttribute(Qt::WA_TransparentForMouseEvents);

    QFont nameFont = m_name->font();
    nameFont.setPointSizeF(nameFont.pointSizeF() * k_nameScale);
    nameFont.setBold(true);
    m_name->setFont(nameFont);
    m_name->setProperty("heading", true);   // the app's title type (style.qss)
    m_facts->setTextFormat(Qt::RichText);
    for (QLabel* text : {m_name, m_facts})
        text->setContentsMargins(k_textMargin, 0, k_textMargin, 0);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_art, 0, Qt::AlignHCenter);
    layout->addWidget(m_name);
    layout->addWidget(m_facts);
    layout->addStretch(1);
}

QSize ProjectTile::sizeHint() const
{
    return QWidget::sizeHint().expandedTo(minimumSize());
}

int ProjectTile::textWidth() const
{
    const QMargins frame = layout()->contentsMargins();
    return k_tileWidth - frame.left() - frame.right() - 2 * k_textMargin;
}

void ProjectTile::setName(const QString& name)
{
    setObjectName(QStringLiteral("tile-") + name);
    setAccessibleName(name);
    m_name->setText(m_name->fontMetrics().elidedText(name, Qt::ElideRight, textWidth()));
    m_name->setToolTip(name);
}

void ProjectTile::setFacts(const QStringList& lines, int warnLine)
{
    QStringList html;
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = m_facts->fontMetrics().elidedText(lines[i], Qt::ElideRight, textWidth()).toHtmlEscaped();
        html << (i == warnLine ? QStringLiteral("<span style=\"color:%1\">%2</span>").arg(k_warningColour.name(), line)
                               : line);
    }
    m_facts->setText(html.join(QStringLiteral("<br>")));
}

void ProjectTile::setPages(const QStringList& files, const QString& cacheDir)
{
    const QStringList first = files.mid(0, k_stackPages);
    if (first == m_files)
        return;
    m_files = first;
    auto* fan = static_cast<Fan*>(m_art);
    if (first.isEmpty()) {
        fan->setPages({});
        return;
    }

    auto* watcher = new QFutureWatcher<QStringList>(this);   // goes with the tile, its answer with it
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [fan, watcher] {
        QList<QPixmap> pages;
        for (const QString& thumb : watcher->result())
            if (const QPixmap page(thumb); !page.isNull())
                pages << page;
        fan->setPages(pages);
        watcher->deleteLater();
    });
    std::vector<std::string> paths;
    for (const QString& file : first)
        paths.push_back(file.toStdString());
    const std::string dir = cacheDir.toStdString();
    watcher->setFuture(QtConcurrent::run([paths, dir]() -> QStringList {
        QStringList thumbs;
        for (const std::string& path : paths) {
            try {
                thumbs << QString::fromStdString(Platemaker::Infrastructure::ThumbnailCache(dir).getOrGenerate(path));
            } catch (...) {
                // a page that cannot be read is left out of the fan
            }
        }
        return thumbs;
    }));
}
