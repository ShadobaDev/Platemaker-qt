#include "cutdialog.hpp"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr double k_percent = 100.0;
constexpr int    k_mostGapChange = 25;   //!< Per cent: past it the author's rhythm is not theirs any more.
constexpr double k_sameShare = 1e-6;    //!< Of a per cent: rounding does not make 5 % read as 6.

// Where the choices are remembered.
const QString k_heightKey(QStringLiteral("storyboard/pageHeight")), k_gapsKey(QStringLiteral("storyboard/gapChange")),
    k_sideKey(QStringLiteral("storyboard/longestSide")), k_megapixelsKey(QStringLiteral("storyboard/megapixels"));

QString pixels(int n)
{
    return QLocale().toString(n);
}

}  // namespace

Storyboard::PageRules CutDialog::savedRules(const Storyboard::Drawing& drawing)
{
    const QSettings       settings;
    Storyboard::PageRules rules;
    rules.width         = drawing.width;
    rules.marginsAcross = drawing.marginsAcross;
    rules.marginsDown   = drawing.marginsDown;
    // A chapter with a canvas profile aims at that; without one, at the height last asked for.
    rules.target      = drawing.height > 0 ? drawing.height : settings.value(k_heightKey, rules.target).toInt();
    rules.gapChange   = settings.value(k_gapsKey, rules.gapChange).toDouble();
    rules.longestSide = settings.value(k_sideKey, rules.longestSide).toInt();
    rules.megapixels  = settings.value(k_megapixelsKey, rules.megapixels).toDouble();
    for (const Storyboard::Drawing::Size& size : drawing.sizes)
        rules.sizes.append(size.height);
    return rules;
}

CutDialog::CutDialog(const Script::Document& script, const Storyboard::Drawing& drawing, QWidget* parent)
    : QDialog(parent), m_script(script), m_drawing(drawing), m_cut(script)
{
    setWindowTitle(tr("Cut into pages"));
    setObjectName(QStringLiteral("CutDialog"));
    const Storyboard::PageRules saved = savedRules(drawing);

    m_height = new QSpinBox;
    m_height->setObjectName(QStringLiteral("cutHeight"));
    m_height->setRange(100, 99999);
    m_height->setSingleStep(160);
    m_height->setSuffix(tr(" px"));
    m_height->setValue(saved.target);
    m_height->setToolTip(tr("Pages come as near this height as the gaps between the panels allow."));
    m_gaps = new QSpinBox;
    m_gaps->setObjectName(QStringLiteral("cutGaps"));
    m_gaps->setRange(0, k_mostGapChange);
    m_gaps->setSuffix(tr(" %"));
    m_gaps->setValue(int(std::lround(saved.gapChange * k_percent)));
    m_gaps->setToolTip(tr("A little freedom lets most pages be of the same few sizes, each with one canvas profile. With none, "
                          "nearly every page is of a size of its own."));
    m_side = new QSpinBox;
    m_side->setObjectName(QStringLiteral("cutSide"));
    m_side->setRange(1000, 99999);
    m_side->setSuffix(tr(" px"));
    m_side->setValue(saved.longestSide);
    m_megapixels = new QDoubleSpinBox;
    m_megapixels->setObjectName(QStringLiteral("cutMegapixels"));
    m_megapixels->setRange(1.0, 9999.0);
    m_megapixels->setDecimals(0);
    m_megapixels->setSuffix(tr(" million px"));
    m_megapixels->setValue(saved.megapixels);
    const QString limits = tr("What your drawing program takes, margins included. Procreate: 16384 px a side, and 134 million "
                              "pixels on the newest iPads, 67, 52 or 33 on older ones. A smaller canvas leaves it more layers.");
    m_side->setToolTip(limits);
    m_megapixels->setToolTip(limits);

    auto* form = new QFormLayout;
    form->addRow(tr("Page height, without margins"), m_height);
    form->addRow(tr("Gaps may change by up to"), m_gaps);
    form->addRow(tr("Longest side"), m_side);
    form->addRow(tr("Largest canvas"), m_megapixels);
    m_says = new QLabel;
    m_says->setObjectName(QStringLiteral("cutSays"));
    m_says->setWordWrap(true);
    m_says->setMinimumWidth(fontMetrics().averageCharWidth() * 62);
    m_says->setMinimumHeight(fontMetrics().lineSpacing() * 5);   // what is said comes and goes: the buttons stay put
    m_says->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_ok          = buttons->addButton(tr("Cut"), QDialogButtonBox::AcceptRole);
    m_ok->setObjectName(QStringLiteral("cutOk"));
    m_ok->setDefault(true);
    const QList<Storyboard::Page> pages = Storyboard::pagesOf(script);
    if (std::any_of(pages.cbegin(), pages.cend(), [](const Storyboard::Page& p) { return p.bottom.has_value(); })) {
        QPushButton* remove = buttons->addButton(tr("Remove the cuts"), QDialogButtonBox::ActionRole);
        remove->setObjectName(QStringLiteral("cutRemove"));
        connect(remove, &QPushButton::clicked, this, [this] {
            m_cut = m_script;
            Storyboard::removeCuts(m_cut);
            m_removed = true;
            accept();
        });
    }
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        save();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_says, 1);
    layout->addWidget(buttons);
    for (const QSpinBox* b : {m_height, m_gaps, m_side})
        connect(b, &QSpinBox::valueChanged, this, &CutDialog::preview);
    connect(m_megapixels, &QDoubleSpinBox::valueChanged, this, &CutDialog::preview);
    preview();
}

Storyboard::PageRules CutDialog::rules() const
{
    Storyboard::PageRules rules = savedRules(m_drawing);
    rules.target      = m_height->value();
    rules.gapChange   = m_gaps->value() / k_percent;
    rules.longestSide = m_side->value();
    rules.megapixels  = m_megapixels->value();
    return rules;
}

void CutDialog::save() const
{
    QSettings settings;
    if (m_drawing.height == 0)
        settings.setValue(k_heightKey, m_height->value());
    settings.setValue(k_gapsKey, m_gaps->value() / k_percent);
    settings.setValue(k_sideKey, m_side->value());
    settings.setValue(k_megapixelsKey, m_megapixels->value());
}

void CutDialog::preview()
{
    const Storyboard::PageRules rules = this->rules();
    m_cut                             = m_script;
    const Storyboard::Cut cut         = Storyboard::cutIntoPages(m_cut, rules);
    m_ok->setEnabled(cut.done());
    if (!cut.done()) {
        const auto [first, last] = cut.stuck;
        m_says->setText(rules.tallest() == 0
                            ? tr("The strip is wider than your drawing program takes.")
                        : first == last
                            ? tr("Panel %1 is too tall: a page may be %2 px at most, without its margins. Make it shorter.")
                                  .arg(first + 1).arg(pixels(rules.tallest()))
                            : tr("Panels %1 to %2 stand together, with no gap to cut in, and are too tall for one page: %3 px at "
                                 "most, without its margins. Leave a gap between two of them, or make them shorter.")
                                  .arg(first + 1).arg(last + 1).arg(pixels(rules.tallest())));
        return;
    }

    QList<int> sizes = cut.heights;
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    QStringList lines{tr("%n page(s):", nullptr, int(cut.heights.size()))};
    for (const int size : std::as_const(sizes)) {
        const auto known = std::find_if(m_drawing.sizes.cbegin(), m_drawing.sizes.cend(),
                                        [size](const Storyboard::Drawing::Size& s) { return s.height == size; });
        lines << tr("%1 × %2 px, %3").arg(cut.heights.count(size)).arg(pixels(size),
                     known == m_drawing.sizes.cend() ? tr("a size with no canvas profile yet") : known->name);
    }
    if (cut.gapChange > 0.0)
        lines << tr("Gaps change by up to %1 %.").arg(int(std::ceil(cut.gapChange * k_percent - k_sameShare)));
    const auto drawn = std::count_if(m_script.pages.cbegin(), m_script.pages.cend(), [](const Script::Page& p) {
        return !Script::valueOf(p.meta, Script::k_pageId).isEmpty()
               && std::any_of(p.texts.cbegin(), p.texts.cend(), [](const Script::Text& t) { return t.panel; });
    });
    if (drawn > 0)
        lines << tr("%n page(s) drawn already stay as they are.", nullptr, int(drawn));
    m_says->setText(lines.join(QLatin1Char('\n')));
}
