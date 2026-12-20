#include "preferencesdialog.hpp"
#include "diffview.hpp"

#include "objectstack/canvasmenu.hpp"
#include "properties/shapeeditor.hpp"
#include "tilesize.hpp"
#include "toolrail/toolrail.hpp"

#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QSlider>
#include <QVBoxLayout>

using StripEdit::CanvasMenuSettings;

PreferencesDialog::PreferencesDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Preferences"));
    const CanvasMenuSettings now = CanvasMenuSettings::load();

    auto* menu = new QGroupBox(tr("Strip canvas: right-click menu"), this);
    auto* form = new QFormLayout(menu);

    // Radio buttons whose id is the enum's value, so reading one back is a cast.
    const auto choices = [menu](QButtonGroup*& group, const QStringList& names, int checked) {
        group     = new QButtonGroup(menu);
        auto* box = new QVBoxLayout;
        for (int i = 0; i < names.size(); ++i) {
            auto* b = new QRadioButton(names.at(i), menu);
            b->setChecked(i == checked);
            group->addButton(b, i);
            box->addWidget(b);
        }
        return box;
    };
    form->addRow(tr("Form:"), choices(m_form, {tr("Buttons around the pointer"),
                                               tr("A plain list")},
                                      static_cast<int>(now.form)));
    form->addRow(tr("Choosing:"), choices(m_drive, {tr("Click"),
                                                    tr("Click, or hold the right button, move to an action and release")},
                                          now.flick ? 1 : 0));

    m_size = new QComboBox(menu);
    m_size->addItems({tr("Normal"), tr("Compact"), tr("Small")});
    m_size->setCurrentIndex(static_cast<int>(now.listSize));
    form->addRow(tr("Menu size:"), m_size);

    m_dim = new QSlider(Qt::Horizontal, menu);
    m_dim->setRange(0, CanvasMenuSettings::k_maxDim);
    m_dim->setValue(now.dimPercent);
    auto* dimValue = new QLabel(menu);
    const auto showDim = [dimValue](int v) { dimValue->setText(tr("%1 %").arg(v)); };
    showDim(now.dimPercent);
    connect(m_dim, &QSlider::valueChanged, this, showDim);
    auto* dimRow = new QHBoxLayout;
    dimRow->addWidget(m_dim, 1);
    dimRow->addWidget(dimValue);
    form->addRow(tr("Dim:"), dimRow);

    // The size and the dim belong to the buttons' form: the plain menu is the system's own.
    const auto formChanged = [this] {
        const bool buttons = m_form->checkedId() == static_cast<int>(CanvasMenuSettings::Form::Buttons);
        for (QAbstractButton* b : m_drive->buttons())
            b->setEnabled(buttons);
        m_size->setEnabled(buttons);
        m_dim->setEnabled(buttons);
    };
    connect(m_form, &QButtonGroup::idClicked, this, formChanged);
    formChanged();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* editor     = new QGroupBox(tr("Strip editor"), this);
    auto* editorForm = new QFormLayout(editor);
    m_tiles          = new QComboBox(editor);
    m_tiles->addItems({tr("Large"), tr("Medium"), tr("Small")});   // in TileSize's order
    m_tiles->setCurrentIndex(static_cast<int>(StripEdit::savedTileSize()));
    editorForm->addRow(tr("Tool and shape icons:"), m_tiles);

    auto* page = new QVBoxLayout(this);
    page->addWidget(menu);
    page->addWidget(editor);
    page->addWidget(buttons);
}

void PreferencesDialog::accept()
{
    CanvasMenuSettings s;
    s.form       = static_cast<CanvasMenuSettings::Form>(m_form->checkedId());
    s.flick      = m_drive->checkedId() == 1;
    s.listSize   = static_cast<CanvasMenuSettings::ListSize>(m_size->currentIndex());
    s.dimPercent = m_dim->value();
    s.save();

    // The tiles already on screen take the new size now; the ones built later read it themselves.
    StripEdit::saveTileSize(static_cast<StripEdit::TileSize>(m_tiles->currentIndex()));
    for (QWidget* window : QApplication::topLevelWidgets()) {
        for (StripEdit::ToolRail* rail : window->findChildren<StripEdit::ToolRail*>())
            rail->applyTileSize();
        for (StripEdit::ShapeEditor* shapes : window->findChildren<StripEdit::ShapeEditor*>())
            shapes->applyTileSize();
        for (Diff::View* diff : window->findChildren<Diff::View*>())
            diff->applyTileSize();
    }
    QDialog::accept();
}
