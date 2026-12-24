#include "objectstate/objectstate.hpp"
#include "objectstate/categorytabs.hpp"
#include "numberbox.hpp"
#include "chain.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QIcon>
#include <QEvent>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "badge.hpp"
#include "collapsiblesection.hpp"
#include "presetstore.hpp"
#include "properties/censoreditor.hpp"
#include "properties/effectseditor.hpp"
#include "properties/maskeditor.hpp"
#include "properties/shapeeditor.hpp"
#include "properties/skineditor.hpp"
#include "properties/styleeditor.hpp"
#include "properties/taileditor.hpp"
#include "properties/taillisteditor.hpp"
#include "properties/texteditor.hpp"
#include "properties/textureeditor.hpp"

namespace StripEdit {

namespace {

constexpr double k_minPercent = 1.0;      //!< Below this a picture is a dot nobody can grab back.
constexpr double k_maxPercent = 2000.0;   //!< A sound effect ten times the strip's width is still work.
constexpr double k_barMaxPercent = 400.0;   //!< Where the number box's bar ends: 100 % a quarter along it.


//! Where an expanded section is remembered — a working preference, so it follows the artist.
QString expansionKey(PropertyGroup g)
{
    return QStringLiteral("stripEditor/objectState/expanded/%1").arg(int(g));
}

//! Open on a first run: what is edited most, and what is looked at most.
bool expandedByDefault(PropertyGroup g)
{
    return g == PropertyGroup::Text || g == PropertyGroup::Skin || g == PropertyGroup::TailItem
        || g == PropertyGroup::Mask || g == PropertyGroup::Censor;
}

//! What OBJECT STATE calls one object: a picture by its file (which picture it is tells it from the next one), else
//! what it is.
QString subjectName(const Composition& c)
{
    return c.picture    ? c.picture->file
         : isCensor(c)  ? ObjectState::tr("Censor")
         : c.balloon    ? ObjectState::tr("Bubble")
                        : ObjectState::tr("Text");
}

/**
 * \brief Where a part of the panel sits: above the tabs, for every object that has it, or on one tab.
 *
 * A tab answers one question about the object: its form, its paint, its words.
 */
enum class Category { Shape, Style, Text, Object };

/**
 * \brief The one table placing every group. No `default`: a group added later does not build until it has a
 *        place (an unhandled enumerator is an error in this build).
 */
Category categoryOf(PropertyGroup g)
{
    switch (g) {
    case PropertyGroup::Shape:
    case PropertyGroup::Tail:
    case PropertyGroup::TailItem:
    case PropertyGroup::Mask:
        return Category::Shape;
    case PropertyGroup::Skin:
    case PropertyGroup::Style:
    case PropertyGroup::Texture:
    case PropertyGroup::Effects:
    case PropertyGroup::Censor:
        return Category::Style;
    case PropertyGroup::Text:
        return Category::Text;
    // Every object has these, so they never make a tab: a picture's size and the blend, above the tabs.
    case PropertyGroup::Placement:
    case PropertyGroup::Size:
    case PropertyGroup::Compositing:
        return Category::Object;
    }
    return Category::Object;
}

QString sectionTitle(PropertyGroup g)
{
    switch (g) {
    case PropertyGroup::Shape: return ObjectState::tr("Shape");
    case PropertyGroup::Skin:    return ObjectState::tr("Fill");
    case PropertyGroup::Style:   return ObjectState::tr("Line");
    case PropertyGroup::Texture: return ObjectState::tr("Texture");
    case PropertyGroup::Effects: return ObjectState::tr("Effects");
    case PropertyGroup::Text:  return ObjectState::tr("Text");
    case PropertyGroup::Tail:  return ObjectState::tr("Tails");
    case PropertyGroup::TailItem: return ObjectState::tr("Tail");
    case PropertyGroup::Mask:  return ObjectState::tr("Mask");
    case PropertyGroup::Censor: return ObjectState::tr("Effect");
    default: break;
    }
    return {};
}

/**
 * Shows @p follower while any of @p watched is shown, as they are shown and hidden: a rule above a block
 * of rows, or rows kept apart from their section. One place for it, rather than at every call that shows
 * or hides a block.
 */
void followVisibility(QWidget* follower, const QList<QWidget*>& watched)
{
    struct Follower : QObject
    {
        QWidget*        follower;
        QList<QWidget*> watched;
        Follower(QWidget* f, const QList<QWidget*>& w) : QObject(f), follower(f), watched(w) {}
        void sync() const
        {
            follower->setVisible(std::any_of(watched.cbegin(), watched.cend(),
                                             [](const QWidget* w) { return !w->isHidden(); }));
        }
        bool eventFilter(QObject* o, QEvent* e) override
        {
            if (e->type() == QEvent::ShowToParent || e->type() == QEvent::HideToParent)
                sync();
            return QObject::eventFilter(o, e);
        }
    };
    auto* f = new Follower(follower, watched);
    for (QWidget* w : watched)
        w->installEventFilter(f);
    f->sync();
}

//! The Shape section's content: the tiles, and under them the kind's parameter rows, as TOOL OPTIONS lays them.
QWidget* withShapeParameters(ShapeEditor* shape)
{
    auto* content = new QWidget;
    auto* lay     = new QVBoxLayout(content);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->addWidget(shape);
    lay->addWidget(shape->parameters());
    return content;
}

/**
 * Widens the labels of every form in @p panel to the widest one's, less the indent of a form inside a
 * section, so the forms stacked one under another read as one column: every field starts at one place,
 * whichever rows and sections are shown. The panel's rows are all built with it; none are added later.
 */
void alignLabels(QWidget* panel)
{
    struct Label
    {
        QWidget* widget;
        int      indent;
    };
    QList<Label> labels;
    for (QFormLayout* form : panel->findChildren<QFormLayout*>()) {
        bool inside = false;
        for (const QWidget* w = form->parentWidget(); w && w != panel && !inside; w = w->parentWidget())
            inside = qobject_cast<const CollapsibleSection*>(w) != nullptr;
        for (int row = 0; row < form->rowCount(); ++row)
            if (QLayoutItem* item = form->itemAt(row, QFormLayout::LabelRole); item && item->widget())
                labels.append({item->widget(), inside ? CollapsibleSection::k_contentIndent : 0});
    }
    int column = 0;
    for (const Label& l : std::as_const(labels))
        column = qMax(column, l.indent + l.widget->sizeHint().width());
    for (const Label& l : std::as_const(labels))
        l.widget->setMinimumWidth(column - l.indent);
}

} // namespace

ObjectState::ObjectState(PresetStore& presets, QWidget* parent)
    : QWidget(parent)
    , m_presets(presets)
    , m_groups(this)
{
    auto* lay = new QVBoxLayout(this);

    // Names the subject. The whole answer to "what am I editing", which the artist should never have to
    // work out from which controls happen to be on screen. After it, what the selection currently looks
    // like — a chip, because it reports and does not offer.
    m_subject = new QLabel(this);
    m_subject->setTextFormat(Qt::PlainText);
    QFont subjectFont = m_subject->font();
    subjectFont.setBold(true);
    m_subject->setFont(subjectFont);
    m_subject->setProperty("heading", true);   // the app's title type (style.qss)
    m_header = new QHBoxLayout;
    m_header->addWidget(m_subject);
    m_header->addStretch(1);
    lay->addLayout(m_header);

    // A preset onto what is selected — one or many. It replaces their look, so the editor asks first; the
    // picker shows a prompt and never a pick, since applying is an act and not a state.
    m_presetPicker = new QComboBox(this);
    m_presetPicker->setObjectName(QStringLiteral("presetPicker"));
    m_presetPicker->setPlaceholderText(tr("Apply a preset…"));
    m_presetPicker->setToolTip(tr("Replaces the look of the selected objects with a preset's. Their words, "
                                  "size and tails stay."));
    m_presetPicker->setIconSize(QSize(k_bubbleThumbW, k_bubbleThumbH));
    m_presetPicker->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* reset = new QPushButton(tr("Reset"), this);
    reset->setObjectName(QStringLiteral("resetLook"));
    reset->setObjectName(QStringLiteral("reset"));
    reset->setToolTip(tr("Sets the selected objects' look to the default, as if no preset had been used."));
    m_presetRow = new QWidget(this);
    auto* presetRow = new QHBoxLayout(m_presetRow);
    presetRow->setContentsMargins(0, 0, 0, 0);
    presetRow->addWidget(m_presetPicker, 1);
    presetRow->addWidget(reset);
    reset->setParent(m_presetRow);
    m_presetPicker->setParent(m_presetRow);
    lay->addWidget(m_presetRow);
    connect(&m_presets, &PresetStore::changed, this,
            [this] { refreshPresetPicker(m_pickerBubble, m_pickerText); });
    connect(m_presetPicker, &QComboBox::activated, this, [this](int entry) {
        const QVariant index = m_presetPicker->itemData(entry);
        {
            const QSignalBlocker block(m_presetPicker);
            m_presetPicker->setCurrentIndex(-1);
        }
        if (index.isValid())
            emit presetApplyRequested(index.toInt());
    });
    connect(reset, &QPushButton::clicked, this, &ObjectState::resetLookRequested);

    m_emptyText = tr("Select an object on the strip to edit it.");
    m_emptyHint = new QLabel(m_emptyText, this);
    m_emptyHint->setWordWrap(true);
    m_emptyHint->setAlignment(Qt::AlignCenter);
    m_emptyHint->setEnabled(false);      // reads as inactive without a hardcoded colour
    lay->addWidget(m_emptyHint);

    // The sections on thin tabs, one per category; Size and Blend go above them (inserted below, before the tabs).
    auto* tabs = new CategoryTabs(QStringLiteral("stripEditor/objectState/tab/"), this);
    tabs->setObjectName(QStringLiteral("tabs"));
    tabs->addCategory(tr("Shape"));
    tabs->addCategory(tr("Style"));
    tabs->setPreferred(tabs->addCategory(tr("Text")));   // lettering is what is edited most
    lay->addWidget(tabs);

    // The look's four, then a balloon's tails as a list, then one tail — the last shown only when a tail
    // is the subject.
    m_tailList = new TailListEditor(this);
    m_tail     = new TailEditor(this);
    m_mask     = new MaskEditor(this);
    m_censor   = new CensorEditor(this);
    QList<PropertyGroupEditor*> editors = m_groups.all();
    editors << m_tailList << m_tail << m_mask << m_censor;

    // One section per group, in a fixed order, so a group present on two consecutive selections stays
    // where it was and the panel does not shuffle under the cursor.
    for (PropertyGroupEditor* e : editors) {
        auto* section = new CollapsibleSection(sectionTitle(e->group()), this);
        section->setObjectName(QLatin1String(groupName(e->group())));
        section->setContent(e == m_groups.shape() ? withShapeParameters(m_groups.shape()) : e);
        tabs->addPart(int(categoryOf(e->group())), section);
        m_sections.insert(int(e->group()), section);

        connect(section, &CollapsibleSection::expandedChanged, this, [g = e->group()](bool on) {
            QSettings().setValue(expansionKey(g), on);
        });
    }
    restoreExpansion();

    // One rule under the sections, while any is shown: what follows is not a group's.
    auto* rule = new QFrame(this);
    rule->setFrameShape(QFrame::HLine);
    rule->setFrameShadow(QFrame::Sunken);
    lay->addWidget(rule);
    followVisibility(rule, QList<QWidget*>(m_sections.cbegin(), m_sections.cend()));

    // Above the tabs: what the object *is* composited as (categoryOf(): Size, Compositing). Not one of the
    // groups — it belongs to the overlay, not to the composition — and every kind has it, so it makes no tab.
    // A picture's size, in its own terms. Above blend because it is the bigger question about a
    // picture, and both are the overlay's rather than the drawing's — which is why neither is a group.
    m_scaleRow      = new QWidget(this);
    auto* scaleForm = new QFormLayout(m_scaleRow);
    scaleForm->setContentsMargins(0, 0, 0, 0);
    m_scale = new QDoubleSpinBox(m_scaleRow);
    m_scale->setObjectName(QStringLiteral("scale"));
    m_scale->setRange(k_minPercent, k_maxPercent);
    m_scale->setProperty(NumberBox::k_barMaxProperty, k_barMaxPercent);
    m_scale->setDecimals(1);
    m_scale->setSuffix(tr(" %"));
    m_scale->setSingleStep(5.0);
    m_scale->setToolTip(tr("How big the picture is drawn, as a percentage of its own pixels. 100% is "
                           "one image pixel per strip pixel — the size it was drawn at."));
    scaleForm->addRow(tr("Size"), m_scale);
    lay->insertWidget(lay->indexOf(tabs), m_scaleRow);
    // Live while it moves, settled when it settles — the contract every control in OBJECT STATE follows.
    connect(m_scale, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (!m_populating)
            emit scaleChanged(v);
    });
    connect(m_scale, &QDoubleSpinBox::editingFinished, this, [this] {
        if (!m_populating)
            emit scaleCommitted(m_scale->value());
    });

    m_blend = new BlendEditor(this);
    lay->insertWidget(lay->indexOf(tabs), m_blend);
    connect(m_blend, &BlendEditor::blendPicked, this, &ObjectState::blendPicked);

    // Fit and Delete act on the selection, so they live with the selection.
    m_actions = new QWidget(this);
    auto* actionRow = new QHBoxLayout(m_actions);
    actionRow->setContentsMargins(0, 0, 0, 0);
    auto* fitBtn = new QPushButton(tr("Fit to text"), m_actions);
    fitBtn->setObjectName(QStringLiteral("fitToText"));
    fitBtn->setToolTip(tr("Size the bubble to the line it holds."));
    auto* addBtn = new QPushButton(tr("Add words"), m_actions);
    addBtn->setObjectName(QStringLiteral("addWords"));
    addBtn->setToolTip(tr("More words on this balloon or picture, in a frame of their own."));
    auto* delBtn = new QPushButton(tr("Delete"), m_actions);
    delBtn->setObjectName(QStringLiteral("deleteObject"));
    m_fitButton      = fitBtn;
    m_addWordsButton = addBtn;
    m_deleteButton = delBtn;
    actionRow->addWidget(fitBtn);
    actionRow->addWidget(addBtn);
    actionRow->addWidget(delBtn);
    lay->addWidget(m_actions);
    lay->addStretch(1);
    alignLabels(this);

    // Row by row, not the panel's own minimum: that leaves out the tabs behind and the sections folded.
    for (const QWidget* row : {m_presetRow, m_scaleRow, static_cast<QWidget*>(m_blend), m_actions})
        m_neededWidth = qMax(m_neededWidth, row->minimumSizeHint().width());
    for (const PropertyGroupEditor* e : std::as_const(editors))
        m_neededWidth = qMax(m_neededWidth, CollapsibleSection::k_contentIndent + e->minimumSizeHint().width());
    const QMargins edges = lay->contentsMargins();
    m_neededWidth += edges.left() + edges.right();

    m_commitTimer = new QTimer(this);
    m_commitTimer->setSingleShot(true);
    m_commitTimer->setInterval(k_commitDebounceMs);
    connect(m_commitTimer, &QTimer::timeout, this, [this] {
        if (commitWaitsForRelease(m_commitTimer))
            return;
        if (!m_subjects.isEmpty())
            emit committedMany(m_subjects);
        else if (m_hasComposition)
            emit committed(m_composition);
    });

    // A group editor reports the same two things whatever it edits, so every editor maps onto the two
    // signals this panel emits, once.
    for (PropertyGroupEditor* e : editors) {
        connect(e, &PropertyGroupEditor::changed,    this, [this] { onControlChanged(); });
        connect(e, &PropertyGroupEditor::committed, this, [this] {
            if (!m_subjects.isEmpty())
                emit committedMany(m_subjects);
            else if (m_hasComposition)
                emit committed(m_composition);
        });
    }
    // Picking a speaking shape gives a tail to a balloon with none, and no shape drops one — connected
    // before the collector above runs, because Qt calls slots in connection order and the tails editor
    // has to hear first.
    connect(m_groups.shape(), &ShapeEditor::picked, this, [this] {
        if (!isCensor(m_composition))   // a censor is its area: no shape gives it a tail
            m_tailList->shapeChanged(m_groups.shape()->values());
    });

    connect(fitBtn, &QPushButton::clicked, this, [this] { if (m_hasComposition) emit fitRequested(); });
    connect(addBtn, &QPushButton::clicked, this, [this] { if (m_hasComposition) emit addWordsRequested(); });
    // Delete asks how *many* are selected, not whether one composition is bound: with several selected there
    // is nothing to bind and still everything to remove.
    connect(delBtn, &QPushButton::clicked, this, [this] { if (m_selectionCount > 0) emit deleteRequested(); });

    clearSelection();
}

void ObjectState::setComposition(const Composition& a)
{
    m_tailSet.clear();
    m_composition      = a;
    m_tailIndex     = -1;
    m_wordsId = {};
    m_groups.text()->setWords({});
    m_bodyId = {};
    m_maskId = {};
    m_groups.shape()->setBody({});
    m_tailList->setBody({});
    m_hasComposition   = true;
    m_selectionCount = 1;

    m_populating = true;
    m_subjects.clear();
    m_groups.bind(m_composition);
    m_tailList->bindOne(m_composition);
    m_censor->bindOne(m_composition);
    m_groups.shape()->setTailless(isCensor(m_composition));
    m_populating = false;

    m_subject->setText(subjectName(m_composition));
    m_subject->setVisible(true);
    refreshLook();
    m_emptyHint->setText(m_emptyText);
    m_emptyHint->setVisible(false);
    m_actions->setVisible(true);
    // A picture's box is the picture's, not its words'; a censor has none.
    m_fitButton->setVisible(!m_composition.picture.has_value() && !isCensor(m_composition));
    // Words need a seat: a balloon's or a picture's. A text object is its one words.
    m_addWordsButton->setVisible(std::any_of(m_composition.words.cbegin(), m_composition.words.cend(),
                                             [this](const Words& w) { return seated(m_composition, w); }));
    m_deleteButton->setText(tr("Delete"));
    m_deleteButton->setVisible(true);
    applyKindVisibility();
}

void ObjectState::setMixedSubjects(int count)
{
    m_subjects.clear();
    m_tailSet.clear();
    m_hasComposition    = false;
    m_selectionCount = count;
    m_tailIndex      = -1;
    m_wordsId = {};
    m_groups.text()->setWords({});
    m_bodyId = {};
    m_maskId = {};
    m_groups.shape()->setBody({});
    m_tailList->setBody({});
    m_commitTimer->stop();

    m_subject->setText(tr("%n objects", "", count));
    m_subject->setVisible(true);
    m_emptyHint->setText(tr("A balloon and a tail have only their position in common — drag to "
                            "move them together."));
    m_emptyHint->setVisible(true);
    m_actions->setVisible(true);
    m_fitButton->setVisible(false);
    m_addWordsButton->setVisible(false);
    m_scaleRow->setVisible(false);
    m_deleteButton->setText(tr("Delete"));
    m_deleteButton->setVisible(true);
    for (auto it = m_sections.cbegin(); it != m_sections.cend(); ++it)
        it.value()->setVisible(false);
    refreshLook();
}

void ObjectState::setCompositions(const QList<Composition>& objects)
{
    m_subjects       = objects;
    m_tailSet.clear();
    m_hasComposition    = false;   // no single composition, so the single-subject signals stay quiet
    m_selectionCount = static_cast<int>(objects.size());
    m_tailIndex      = -1;
    m_wordsId = {};
    m_groups.text()->setWords({});
    m_bodyId = {};
    m_maskId = {};
    m_groups.shape()->setBody({});
    m_tailList->setBody({});
    m_commitTimer->stop();

    // A role is a property several kinds share, so each group is bound to the objects that have it: the
    // lettering's colour every object has, a fill only something with a silhouette does. Binding a
    // shapeless object into the skin group would have it vote "Mixed" with values it never uses.
    PropertyGroupEditor::Subjects all;
    PropertyGroupEditor::Subjects shaped;
    all.reserve(objects.size());
    for (const Composition& a : objects) {
        all.append(&a);
        if (a.balloon.has_value() && !isCensor(a))   // a censor's balloon is its area, with no look of its own
            shaped.append(&a);
    }

    m_populating = true;
    m_groups.skin()->bind(shaped);
    m_groups.style()->bind(shaped);   // a line style roughens an outline; a caption has none to roughen
    m_groups.texture()->bind(shaped);
    m_groups.effects()->bind(shaped);
    m_groups.text()->bind(all);
    m_populating = false;

    m_subject->setText(tr("%n objects", "", m_selectionCount));
    m_subject->setVisible(true);
    refreshLook();
    m_emptyHint->setVisible(false);
    m_actions->setVisible(true);
    m_fitButton->setVisible(false);   // one box cannot be fitted to several texts
    m_addWordsButton->setVisible(false);
    m_scaleRow->setVisible(false);    // one spin box cannot be several pictures' sizes
    m_deleteButton->setText(tr("Delete"));
    m_deleteButton->setVisible(true);

    // **The union**: a section is here when at least one of them carries that group — carriesGroup()
    // answers for each, as it does for a single subject.
    //
    // Shape and the tails are **absent** for a set on purpose, and that is a policy of this surface
    // rather than something about the compositions: giving several objects one shape is a conversion, which
    // is its own act with its own menu, and adding a tail to five balloons is five objects, not one
    // property.
    for (auto it = m_sections.cbegin(); it != m_sections.cend(); ++it) {
        const auto g = static_cast<PropertyGroup>(it.key());
        const bool forASet = g != PropertyGroup::Shape && g != PropertyGroup::Tail && g != PropertyGroup::Censor;
        it.value()->setVisible(forASet
                               && std::any_of(objects.cbegin(), objects.cend(),
                                              [g](const Composition& a) { return carriesGroup(a, g); }));
    }
}

void ObjectState::setTails(const QList<Composition>& balloons, const QList<QPair<int, int>>& tails)
{
    m_subjects       = balloons;
    m_tailSet        = tails;
    m_tailIndex      = -1;
    m_wordsId = {};
    m_groups.text()->setWords({});
    m_bodyId = {};
    m_maskId = {};
    m_groups.shape()->setBody({});
    m_tailList->setBody({});
    m_hasComposition      = false;
    m_selectionCount = int(tails.size());

    QList<TailProperties> bound;
    for (const auto& [balloon, tail] : tails)
        bound << TailProperties::from(balloons.at(balloon), tail);
    m_populating = true;
    m_tail->bindTails(bound);
    m_populating = false;

    m_subject->setText(tr("%n tails", "", int(tails.size())));
    m_subject->setVisible(true);
    refreshLook();
    m_emptyHint->setVisible(false);
    m_actions->setVisible(true);
    m_fitButton->setVisible(false);
    m_addWordsButton->setVisible(false);
    m_scaleRow->setVisible(false);
    m_deleteButton->setText(tr("Delete tails"));
    applyKindVisibility();
}

void ObjectState::setTail(const Composition& a, int index)
{
    m_tailSet.clear();
    m_composition      = a;
    m_tailIndex     = index;
    m_wordsId = {};
    m_groups.text()->setWords({});
    m_bodyId = {};
    m_maskId = {};
    m_groups.shape()->setBody({});
    m_tailList->setBody({});
    m_hasComposition   = true;
    m_selectionCount = 1;

    m_subjects.clear();
    m_populating = true;
    m_tail->setIndex(index);
    m_tail->bindOne(m_composition);
    m_populating = false;

    m_subject->setText(tr("Tail %1").arg(index + 1));
    m_subject->setVisible(true);
    refreshLook();
    m_emptyHint->setVisible(false);
    m_actions->setVisible(true);
    m_fitButton->setVisible(false);   // a tail holds no text to fit
    m_addWordsButton->setVisible(false);
    m_scaleRow->setVisible(false);
    m_deleteButton->setText(tr("Delete tail"));
    m_deleteButton->setVisible(true);
    applyKindVisibility();
}

void ObjectState::setWords(const Composition& a, ElementId id)
{
    setComposition(a);   // the object's state, then narrowed to the words
    m_wordsId = id;
    m_populating = true;
    m_groups.text()->setWords(id);
    m_groups.text()->bindOne(m_composition);
    m_populating = false;

    int index = 0;
    while (index < m_composition.words.size() && m_composition.words.at(index).id != id)
        ++index;
    m_subject->setText(tr("Words %1").arg(index + 1));
    m_deleteButton->setText(tr("Delete words"));
    m_deleteButton->setVisible(m_composition.words.size() > 1);   // the last words are never deleted
    refreshLook();
    applyKindVisibility();
}

void ObjectState::setBody(const Composition& a, ElementId id)
{
    setComposition(a);   // the object's state, then narrowed to the body
    m_bodyId = id;
    m_populating = true;
    m_groups.shape()->setBody(id);
    m_groups.shape()->bindOne(m_composition);
    m_tailList->setBody(id);
    m_tailList->bindOne(m_composition);
    m_populating = false;

    const QList<ElementId> order = m_composition.balloon ? Chain::order(*m_composition.balloon) : QList<ElementId>();
    m_subject->setText(tr("Bubble %1").arg(order.indexOf(id) + 1));
    // An end of the chain only: a middle bubble would split the balloon in two.
    m_deleteButton->setText(tr("Delete bubble"));
    m_deleteButton->setVisible(order.size() > 1 && (order.first() == id || order.last() == id));
    refreshLook();
    applyKindVisibility();
}

void ObjectState::setMask(const Composition& a, ElementId id)
{
    setComposition(a);   // the object's state, then narrowed to its mask
    m_maskId     = id;
    m_populating = true;
    m_groups.shape()->setBody(id);   // the region's shape, if it has one alone (ShapeProperties::from())
    m_groups.shape()->bindOne(m_composition);
    m_mask->bindOne(m_composition);
    m_populating = false;

    m_subject->setText(tr("Mask"));
    m_fitButton->setVisible(false);        // a mask holds no text, and adds none
    m_addWordsButton->setVisible(false);
    m_deleteButton->setText(tr("Delete mask"));
    m_deleteButton->setVisible(true);
    refreshLook();
    applyKindVisibility();
}

void ObjectState::clearSelection()
{
    m_tailSet.clear();
    m_hasComposition    = false;
    m_selectionCount = 0;
    m_tailIndex      = -1;
    m_wordsId = {};
    m_groups.text()->setWords({});
    m_bodyId = {};
    m_maskId = {};
    m_groups.shape()->setBody({});
    m_tailList->setBody({});
    m_subjects.clear();
    m_commitTimer->stop();

    // Gone, not greyed. There is no object, so there are no properties — and a greyed control would
    // promise one that arriving later would not deliver.
    refreshLook();
    m_subject->setVisible(false);
    m_emptyHint->setVisible(true);
    m_actions->setVisible(false);
    m_scaleRow->setVisible(false);
    // The blend row is shown by the controller (setSelectionBlend()), and the controller says nothing
    // until something is selected — so a panel that has never had a subject showed it from the start.
    m_blend->setVisible(false);
    for (CollapsibleSection* s : std::as_const(m_sections))
        s->setVisible(false);
}

void ObjectState::focusText()
{
    m_groups.text()->focusContent();
}

void ObjectState::applyKindVisibility()
{
    // A selected tail is a subject of its own with one section, and the balloon's groups stay the
    // balloon's. Otherwise: a shapeless object has no silhouette, so there is nothing to fill, nothing
    // to roughen, nothing for a tail to grow from — **and no silhouette to choose between**, which is
    // why Shape goes with them. Shape answers *which* balloon; whether there is a balloon at all is a
    // kind, and kinds are changed by *Convert to ▸*. The text is the only group every kind carries.
    //
    // The editors are still bound and still written back (`PropertyGroupSet::collect()` writes every
    // group), and a balloon's group writes nothing to an object with no balloon — which is exactly what
    // must happen: a panel may not convert an object by being edited.
    for (auto it = m_sections.cbegin(); it != m_sections.cend(); ++it) {
        const auto g = static_cast<PropertyGroup>(it.key());
        // A selected tail is a subject of its own with exactly one section; otherwise the composition
        // answers, through the same rule a set is measured by.
        it.value()->setVisible(tailSubject() ? g == PropertyGroup::TailItem
                               : !m_wordsId.isNull() ? g == PropertyGroup::Text
                               // A mask's regions are the mask tools', never picked from the shapes: no Shape.
                               : !m_maskId.isNull()  ? g == PropertyGroup::Mask
                               : !m_bodyId.isNull()  ? g == PropertyGroup::Shape || g == PropertyGroup::Tail
                                                : carriesGroup(m_composition, g));
    }
}


void ObjectState::setPictureScale(std::optional<double> percent)
{
    m_scaleRow->setVisible(percent.has_value());
    if (!percent)
        return;
    m_populating = true;
    m_scale->setValue(qBound(k_minPercent, *percent, k_maxPercent));
    m_populating = false;
}

void ObjectState::setSelectionBlend(std::optional<Platemaker::Models::BlendMode> blend,
                                        bool applies)
{
    m_blend->setVisible(applies);
    if (applies)
        m_blend->setBlend(blend);
}

void ObjectState::refreshLook()
{
    // Rebuilt rather than relabelled: a painted chip carries its text, its colours and its tooltip
    // together, and a setter for each would be three ways to leave two of them disagreeing.
    delete m_lookChip;
    m_lookChip = nullptr;

    // Where the look came from: the preset last applied, a hint and not a link. A tail has no look of its
    // own, nothing selected has nothing to report, and a picture's look is whoever drew it.
    PresetOrigin origin;
    bool         mixed = false;
    if (tailSubject() || !m_wordsId.isNull() || !m_bodyId.isNull() || !m_maskId.isNull() || m_selectionCount == 0
        || (m_hasComposition && m_composition.picture.has_value())) {
    } else if (m_hasComposition) {
        origin = m_composition.preset;
    } else if (!m_subjects.isEmpty()) {
        origin = m_subjects.first().preset;
        mixed  = std::any_of(m_subjects.cbegin(), m_subjects.cend(), [&origin](const Composition& a) {
            return a.preset.uid != origin.uid;
        });
    }
    // The picker goes with the chip: shown wherever there is a look a preset could replace.
    // A censor's look is its effect: no preset gives it one.
    const bool hasLook = !(tailSubject() || !m_wordsId.isNull() || !m_bodyId.isNull() || !m_maskId.isNull() || m_selectionCount == 0
                           || (m_hasComposition && (m_composition.picture.has_value() || isCensor(m_composition))))
                      && (m_hasComposition || std::any_of(m_subjects.cbegin(), m_subjects.cend(),
                                                     [](const Composition& a) { return !a.picture.has_value(); }));
    m_presetRow->setVisible(hasLook);
    if (hasLook) {
        // The presets of the selection's kind: a balloon's, a text object's, both for a set of the two.
        const auto bubbleish = [](const Composition& a) { return a.balloon.has_value(); };
        const auto textish   = [](const Composition& a) { return !a.picture.has_value() && !a.balloon.has_value(); };
        const bool bubble = m_hasComposition ? bubbleish(m_composition)
                                        : std::any_of(m_subjects.cbegin(), m_subjects.cend(), bubbleish);
        const bool text   = m_hasComposition ? textish(m_composition)
                                        : std::any_of(m_subjects.cbegin(), m_subjects.cend(), textish);
        if (bubble != m_pickerBubble || text != m_pickerText)
            refreshPresetPicker(bubble, text);
    }

    if (mixed) {
        m_lookChip = makeBadge(toneBadge(BadgeTone::Neutral, tr("Mixed"),
                                         tr("The selected objects were made from different presets, or some from none."),
                                         palette()),
                               this);
    } else if (!origin.isEmpty()) {
        const QString name  = m_presets.originName(origin);
        const bool    known = m_presets.indexOf(origin.uid) >= 0;
        Badge chip = toneBadge(BadgeTone::Neutral, tr("%1-based").arg(name),
                               known ? tr("Made from the preset “%1”. Click to open it in Manage presets.").arg(name)
                                     : tr("Made from the preset “%1”, which is not among your presets. Click to "
                                          "make it one again, from this object.").arg(name),
                               palette());
        if (!known)
            chip.withTextColour(palette().color(QPalette::Disabled, QPalette::WindowText));
        m_lookChip = makeBadge(chip, this, [this, origin] { emit presetOriginClicked(origin); });
    } else {
        return;
    }
    m_header->insertWidget(1, m_lookChip);   // after the subject, before the stretch
}

void ObjectState::refreshPresetPicker(bool bubble, bool text)
{
    m_pickerBubble = bubble;
    m_pickerText   = text;
    const QSignalBlocker block(m_presetPicker);
    m_presetPicker->clear();
    const QList<BubblePreset>& presets = m_presets.presets();
    for (const bool textKind : {false, true}) {
        if (textKind ? !text : !bubble)
            continue;
        if (bubble && text && m_presetPicker->count() > 0)
            m_presetPicker->insertSeparator(m_presetPicker->count());
        for (int i = 0; i < presets.size(); ++i) {
            const BubblePreset& p = presets.at(i);
            if (isTextPreset(p) != textKind)
                continue;
            m_presetPicker->addItem(QIcon(bubbleThumbnail(p.look())),
                                    p.name, i);   // the store's index rides with the entry
        }
    }
    m_presetPicker->setPlaceholderText(m_presetPicker->count() > 0 ? tr("Apply a preset…")
                                                                    : tr("No preset of this kind yet"));
    m_presetPicker->setCurrentIndex(-1);
}

void ObjectState::restoreExpansion()
{
    const QSettings st;
    for (auto it = m_sections.cbegin(); it != m_sections.cend(); ++it) {
        const auto g = static_cast<PropertyGroup>(it.key());
        it.value()->setExpanded(st.value(expansionKey(g), expandedByDefault(g)).toBool());
    }
}

void ObjectState::onControlChanged()
{
    if (m_populating)
        return;

    if (!m_tailSet.isEmpty()) {
        // Several tails: each takes what the artist touched, and keeps the rest — its tip included.
        for (const auto& [balloon, tail] : std::as_const(m_tailSet))
            m_tail->applyEditedToTail(m_subjects[balloon], tail);
        emit changedMany(m_subjects);
        m_commitTimer->start();
        return;
    }

    if (!m_subjects.isEmpty()) {
        // A set: every object takes what the artist touched and keeps everything else of its own.
        for (Composition& a : m_subjects) {
            if (a.balloon.has_value() && !isCensor(a)) {
                m_groups.skin()->applyEditedTo(a);   // a caption with no balloon has no fill to take
                m_groups.style()->applyEditedTo(a);
                m_groups.texture()->applyEditedTo(a);
                m_groups.effects()->applyEditedTo(a);
            }
            m_groups.text()->applyEditedTo(a);
        }
        emit changedMany(m_subjects);
        m_commitTimer->start();
        return;
    }

    if (m_tailIndex >= 0) {
        m_tail->applyTo(m_composition);   // that tail, and nothing else about the balloon
    } else if (!m_wordsId.isNull()) {
        m_groups.text()->applyTo(m_composition);   // those words, and nothing else about the object
    } else if (!m_maskId.isNull()) {
        m_groups.shape()->applyTo(m_composition);   // the mask's shape and fade, nothing else about the object
        m_mask->applyTo(m_composition);
        topUpStyleSeed(m_composition);   // a Torn transition or edge is dealt: an unseeded object gets its own deal
    } else if (!m_bodyId.isNull()) {
        m_groups.shape()->applyTo(m_composition);   // that body's shape and tails, nothing else about the balloon
        m_tailList->applyTo(m_composition);
    } else {
        m_groups.collect(m_composition, m_tailList);
        m_censor->applyTo(m_composition);   // after the fill: Solid's colour is the censor's

        // A shape change can add or remove whole sections — the object is still the same object, so this
        // is the one moment the panel is allowed to re-lay itself out.
        applyKindVisibility();
        m_subject->setText(subjectName(m_composition));
    }

    // One changed property and it is no longer that preset. Computed, so it flips back by itself
    // if the artist edits the value to an exact match again.
    refreshLook();

    if (!m_hasComposition)
        return;

    emit changed(m_composition);
    m_commitTimer->start();
}


}  // namespace StripEdit
