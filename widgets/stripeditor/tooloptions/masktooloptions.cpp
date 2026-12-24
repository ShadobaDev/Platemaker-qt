#include "tooloptions/masktooloptions.hpp"
#include "numberbox.hpp"

#include "segmented.hpp"

#include <QFormLayout>
#include <QLabel>
#include <QSettings>
#include <QSpinBox>

namespace StripEdit {

namespace {

const auto k_subtractKey  = QStringLiteral("stripEditor/maskTools/subtract");
const auto k_sizeKey      = QStringLiteral("stripEditor/maskBrush/size");
const auto k_ellipseKey   = QStringLiteral("stripEditor/maskShape/ellipse");
const auto k_polygonalKey = QStringLiteral("stripEditor/maskLasso/polygonal");
const auto k_toleranceKey = QStringLiteral("stripEditor/maskWand/tolerance");
const auto k_growKey      = QStringLiteral("stripEditor/maskWand/grow");

constexpr int k_defaultSizePx    = 40;     //!< About a letter's height on a page.
constexpr int k_maxSizePx        = 1000;   //!< A panel's width, about: past it a mask is drawn by its nodes.
constexpr int k_sizeBarMaxPx     = 300;    //!< Where the number box's bar ends; typing reaches the maximum.
constexpr int k_maxTolerance     = 255;    //!< A channel's whole range: every colour.
constexpr int k_defaultTolerance = 32;     //!< Photoshop's: a flat colour's grain, not the line beside it.
constexpr int k_maxGrowPx        = 100;    //!< Past a frame's line, about; a wider margin is the brush's.

}  // namespace

MaskToolOptions::MaskToolOptions(QWidget* parent)
    : QWidget(parent)
{
    auto* form = m_form = new QFormLayout(this);

    m_add      = segment(QStringLiteral("add"), tr("Add"), tr("What you draw is added to the selected mask: it hides more."));
    m_subtract = segment(QStringLiteral("subtract"), tr("Subtract"), tr("What you draw is taken from the selected mask: it hides less."));
    form->addRow(tr("Mode"), segmented(this, new QButtonGroup(this), {m_add, m_subtract}));

    m_size = new QSpinBox(this);
    m_size->setObjectName(QStringLiteral("size"));
    m_size->setRange(1, k_maxSizePx);
    m_size->setProperty(NumberBox::k_barMaxProperty, k_sizeBarMaxPx);
    m_size->setSuffix(tr(" px"));
    m_size->setToolTip(tr("The brush's diameter on the strip, whatever the zoom."));
    form->addRow(tr("Size"), m_size);

    QToolButton* rectangle = segment(QStringLiteral("rectangle"), tr("Rectangle"), tr("Drag a box. Shift: a square; Alt: from its centre."));
    m_ellipse = segment(QStringLiteral("ellipse"), tr("Ellipse"), tr("Drag the box round an ellipse. Shift: a circle; Alt: from its centre."));
    m_shape   = segmented(this, new QButtonGroup(this), {rectangle, m_ellipse});
    form->addRow(tr("Shape"), m_shape);

    QToolButton* freehand = segment(QStringLiteral("freehand"), tr("Freehand"), tr("Drag round the area: letting go closes it."));
    m_polygonal = segment(QStringLiteral("polygonal"), tr("Polygonal"),
                          tr("Click each corner; a double click, Enter or a click on the first corner closes it. "
                             "Backspace takes a corner back, Esc drops it, Shift keeps an edge at 45°."));
    m_lasso = segmented(this, new QButtonGroup(this), {freehand, m_polygonal});
    form->addRow(tr("Lasso"), m_lasso);

    m_tolerance = new QSpinBox(this);
    m_tolerance->setObjectName(QStringLiteral("tolerance"));
    m_tolerance->setRange(0, k_maxTolerance);
    m_tolerance->setToolTip(tr("How far a colour may be from the one clicked and still be taken, "
                               "on each of red, green and blue (0 to 255)."));
    form->addRow(tr("Tolerance"), m_tolerance);

    m_grow = new QSpinBox(this);
    m_grow->setObjectName(QStringLiteral("grow"));
    m_grow->setRange(0, k_maxGrowPx);
    m_grow->setSuffix(tr(" px"));
    m_grow->setToolTip(tr("How far the area taken is widened all round: over the line beside a gutter, say."));
    form->addRow(tr("Grow"), m_grow);

    m_flat = new QLabel(tr("The wand takes a flat colour. Screentone and shading are not one colour: "
                           "take them with the lasso or the brush."), this);
    m_flat->setWordWrap(true);
    form->addRow(m_flat);


    const QSettings settings;
    (settings.value(k_subtractKey, false).toBool() ? m_subtract : m_add)->setChecked(true);
    m_size->setValue(settings.value(k_sizeKey, k_defaultSizePx).toInt());
    (settings.value(k_ellipseKey, false).toBool() ? m_ellipse : rectangle)->setChecked(true);
    (settings.value(k_polygonalKey, false).toBool() ? m_polygonal : freehand)->setChecked(true);
    m_tolerance->setValue(settings.value(k_toleranceKey, k_defaultTolerance).toInt());
    m_grow->setValue(settings.value(k_growKey, 0).toInt());
    setTool(m_tool);

    // Each pair's second button is its setting; toggled fires for either click, as the pair is exclusive.
    const auto remember = [this](QToolButton* second, const QString& key) {
        connect(second, &QToolButton::toggled, this, [this, key](bool on) {
            QSettings().setValue(key, on);
            emit changed();
        });
    };
    remember(m_subtract, k_subtractKey);
    remember(m_ellipse, k_ellipseKey);
    remember(m_polygonal, k_polygonalKey);
    const auto rememberValue = [this](QSpinBox* box, const QString& key) {
        connect(box, &QSpinBox::valueChanged, this, [this, key](int value) {
            QSettings().setValue(key, value);
            emit changed();
        });
    };
    rememberValue(m_size, k_sizeKey);
    rememberValue(m_tolerance, k_toleranceKey);
    rememberValue(m_grow, k_growKey);
}

void MaskToolOptions::setTool(MaskTool tool)
{
    m_tool = tool;
    m_form->setRowVisible(m_size, tool == MaskTool::Brush);
    m_form->setRowVisible(m_shape, tool == MaskTool::Shape);
    m_form->setRowVisible(m_lasso, tool == MaskTool::Lasso);
    for (QWidget* row : {static_cast<QWidget*>(m_tolerance), static_cast<QWidget*>(m_grow),
                         static_cast<QWidget*>(m_flat)})
        m_form->setRowVisible(row, tool == MaskTool::Wand);
}

bool MaskToolOptions::adds() const
{
    return m_add->isChecked();
}

int MaskToolOptions::size() const
{
    return m_size->value();
}

MaskStroke MaskToolOptions::stroke() const
{
    switch (m_tool) {
    case MaskTool::Brush:
        return MaskStroke::Brush;
    case MaskTool::Shape:
        return m_ellipse->isChecked() ? MaskStroke::Ellipse : MaskStroke::Rectangle;
    case MaskTool::Lasso:
        return m_polygonal->isChecked() ? MaskStroke::Polygon : MaskStroke::Freehand;
    case MaskTool::Wand:
        return MaskStroke::Wand;
    }
    return MaskStroke::Brush;
}

int MaskToolOptions::tolerance() const
{
    return m_tolerance->value();
}

int MaskToolOptions::grow() const
{
    return m_grow->value();
}

}  // namespace StripEdit
