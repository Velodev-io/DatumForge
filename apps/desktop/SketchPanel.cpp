#include "SketchPanel.hpp"
#include "SupportEditor.hpp"
#include "domain/Documents.hpp"
#include "domain/Expressions.hpp"
#include "model/SupportEditing.hpp"
#include "sketch/ArcGeometry.hpp"
#include "sketch/Constructions.hpp"
#include "sketch/Curves.hpp"
#include "sketch/Dimensions.hpp"
#include "sketch/LineEditing.hpp"
#include "sketch/Slots.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLocale>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardItemModel>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
namespace cad {
using sketch::fields;
namespace {
QString preciseNumber(double value) {
    auto locale = QLocale::c();
    locale.setNumberOptions(QLocale::OmitGroupSeparator);
    return locale.toString(value, 'g', QLocale::FloatingPointShortest);
}
void relationOperands(const sketch::Sketch &s, const QString &kind, QString &a, QString &b,
                      QString &third) {
    if (kind == "Intersection") {
        QStringList ids{a, b, third};
        QString point;
        QStringList curves;
        for (auto id : ids)
            if (!id.isEmpty()) {
                if (s.entity(id).kind == "Point")
                    point = id;
                else
                    curves.append(id);
            }
        if (!point.isEmpty() && curves.size() == 2) {
            a = point;
            b = curves[0];
            third = curves[1];
        }
    }
    // The list is in entity order, not click order. Canonicalize point/curve
    // operands so a later-created point can be constrained to an earlier curve.
    if ((kind == "Coincident" || kind == "Midpoint") && !a.isEmpty() && !b.isEmpty() &&
        s.entity(a).kind != "Point" && s.entity(b).kind == "Point")
        std::swap(a, b);
    // Canvas picks arrive in click order. Tangent stores a line first, so a curve clicked
    // before the line is not refused, as in SolidWorks, where the order does not matter.
    if (kind == "Tangent" && !a.isEmpty() && !b.isEmpty() && s.entity(a).kind != "Line" &&
        s.entity(b).kind == "Line")
        std::swap(a, b);
}
// An arc end placed on an existing point is joined to it, as a snapped click is in
// SolidWorks. A later solve keeps the arc ending there.
void joinArcEnd(sketch::Sketch &s, const QString &arc, int end) {
    auto &e = s.entity(arc);
    QString point;
    s.snap(sketch::curveEnd(s, e, end), 1e-10, 0, &point);
    if (point.isEmpty() || point == e.a)
        return;
    sketch::Constraint join;
    join.kind = "ArcCoincident";
    join.a = arc;
    join.b = point;
    join.value = end;
    s.constraints.push_back(join);
}
bool batchRelation(QString kind) {
    return QStringList{"Horizontal", "Vertical",   "Collinear", "Parallel", "Perpendicular",
                       "Equal",      "Concentric", "Coradial",  "Merge",    "Fixed"}
        .contains(kind);
}
// A selection the relation applies to member by member: more than two entities, or two lines
// made Horizontal or Vertical ("one or more lines", T4 p13), or two entities Fixed.
bool batchSelection(const sketch::Sketch &s, const QString &kind, const QStringList &ids) {
    if (!batchRelation(kind) || ids.size() < 2)
        return false;
    if (ids.size() > 2 || kind == "Fixed")
        return true;
    return (kind == "Horizontal" || kind == "Vertical") &&
           std::all_of(ids.begin(), ids.end(),
                       [&](auto id) { return s.entity(id).kind == "Line"; });
}
std::vector<sketch::Constraint> relationBatch(const sketch::Sketch &s, QString kind,
                                              const QStringList &ids) {
    std::vector<sketch::Constraint> result;
    bool single =
        kind == "Fixed" ||
        ((kind == "Horizontal" || kind == "Vertical") &&
         std::all_of(ids.begin(), ids.end(), [&](auto id) { return s.entity(id).kind == "Line"; }));
    for (int i = single ? 0 : 1; i < ids.size(); ++i) {
        sketch::Constraint c;
        c.kind = kind;
        c.a = single ? ids[i] : ids[0];
        c.b = single ? QString() : ids[i];
        auto reason = sketch::constraintReason(s, kind, c.a, c.b);
        domain::check(reason.isEmpty(), "UnsupportedOperation", reason);
        if (kind == "Fixed") {
            auto p = sketch::location(s, s.entity(c.a));
            c.value = p.x;
            c.second = p.y;
        }
        result.push_back(c);
    }
    return result;
}
} // namespace
SketchPanel::SketchPanel(Client *c, QWidget *p) : QWidget(p), client(c) {
    setObjectName("sketchWorkspace");
    auto *layout = new QHBoxLayout(this);
    auto *split = new QSplitter;
    layout->addWidget(split);
    view = new SketchView;
    split->addWidget(view);
    auto *controls = new QWidget;
    auto *form = new QFormLayout(controls);
    rootForm = form;
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setWidget(controls);
    scroll->setMinimumWidth(280);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *side = new QWidget;
    propertyPane = side;
    side->setObjectName("sketchPropertyManager");
    side->setMaximumWidth(400);
    auto *sideLayout = new QVBoxLayout(side);
    sideLayout->setContentsMargins(0, 0, 0, 0);
    split->addWidget(side);
    split->setSizes({700, 320});
    split->setStretchFactor(0, 1);
    context = new QLabel;
    context->setWordWrap(true);
    context->setTextFormat(Qt::PlainText);
    context->setObjectName("sketchContext");
    context->setMargin(8);
    context->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    sideLayout->addWidget(context);
    sketches = new QComboBox;
    sketches->setObjectName("sketchChoice");
    form->addRow("Sketch", sketches);
    plane = new QComboBox;
    plane->setObjectName("sketchPlane");
    plane->addItems({"XY", "XZ", "YZ"});
    form->addRow("New support plane", plane);
    spatialActivePlane = new QComboBox;
    spatialActivePlane->setObjectName("spatialActivePlane");
    spatialActivePlane->addItems({"XY", "YZ", "ZX"});
    spatialActivePlane->setVisible(false);
    form->addRow("Active 3D plane", spatialActivePlane);
    connect(spatialActivePlane, &QComboBox::currentTextChanged, this,
            [this](const QString &p) { setActiveSpatialPlane(p); });
    connect(view, &SketchView::planeSwitched, this, &SketchPanel::switchActivePlane);
    auto button = [&](QString text, QString id) {
        auto *b = new QPushButton(text);
        b->setObjectName(id);
        b->setAccessibleName(text);
        form->addRow(b);
        return b;
    };
    create = button("New sketch", "newSketchButton");
    edit = button("Edit selected sketch", "editSketchButton");
    tool = new QComboBox;
    tool->setObjectName("sketchTool");
    tool->addItems({"Point", "Line", "Polyline", "Rectangle", "Circle", "Perimeter Circle", "Arc",
                    "3 Point Arc", "Tangent Arc", "Slot", "Ellipse", "EllipticalArc", "Parabola",
                    "Spline", "Select / drag", "Trim / extend", "Smart Dimension"});
    tool->setCurrentText("Select / drag");
    form->addRow("Tool", tool);
    automaticRelations = new QCheckBox("Automatic relations");
    automaticRelations->setObjectName("automaticRelations");
    automaticRelations->setToolTip(
        "Show unconfirmed relation guides after creating or moving geometry");
    form->addRow(automaticRelations);
    reviewInference = button("Review proposed relations", "reviewInference");
    reviewInference->setEnabled(false);
    connect(reviewInference, &QPushButton::clicked, this, &SketchPanel::inferSelection);
    applySpatialProposalBtn = button("Confirm proposed constraint", "applySpatialProposal");
    applySpatialProposalBtn->setVisible(false);
    connect(applySpatialProposalBtn, &QPushButton::clicked, this,
            [this] { applySpatialProposal(); });
    spatialProposalsList = new QListWidget;
    spatialProposalsList->setObjectName("spatialProposalsList");
    spatialProposalsList->setMaximumHeight(90);
    spatialProposalsList->setVisible(false);
    form->addRow("Proposed relations", spatialProposalsList);
    connect(automaticRelations, &QCheckBox::toggled, this, [this](bool enabled) {
        if (!enabled)
            clearInference();
    });
    rectangleMethod = new QComboBox;
    rectangleMethod->setObjectName("sketchRectangleMethod");
    rectangleMethod->setAccessibleName("Rectangle method");
    rectangleMethod->addItems(sketch::rectangleMethods());
    form->addRow("Rectangle method", rectangleMethod);
    connect(rectangleMethod, &QComboBox::currentTextChanged, this, [this] {
        clicks.clear();
        view->cancelPointerInput();
        if (editing)
            rebuild();
        view->setRectangleInput(rectangleMethod->currentText(), {});
    });
    slotMethod = new QComboBox;
    slotMethod->setObjectName("sketchSlotMethod");
    slotMethod->setAccessibleName("Slot method");
    slotMethod->addItems(sketch::slotMethods());
    form->addRow("Slot method", slotMethod);
    slotLengthMode = new QComboBox;
    slotLengthMode->setObjectName("sketchSlotLengthMode");
    slotLengthMode->addItems({"Center to Center", "Overall Length"});
    form->addRow("Slot length convention", slotLengthMode);
    slotAddDimensions = new QCheckBox("Add driving dimensions");
    slotAddDimensions->setObjectName("sketchSlotAddDimensions");
    form->addRow(slotAddDimensions);
    connect(slotMethod, &QComboBox::currentIndexChanged, this, [this] {
        clicks.clear();
        view->cancelPointerInput();
        updateToolFields();
        if (editing)
            rebuild();
    });
    splineDegree = new QSpinBox;
    splineDegree->setRange(1, 5);
    splineDegree->setValue(3);
    splineDegree->setObjectName("sketchSplineDegree");
    form->addRow("Spline degree", splineDegree);
    splineClosed = new QCheckBox("Close spline");
    splineClosed->setObjectName("sketchSplineClosed");
    form->addRow(splineClosed);
    finishSpline = new QPushButton("Complete spline (Enter)");
    finishSpline->setObjectName("completeSketchSpline");
    form->addRow(finishSpline);
    connect(finishSpline, &QPushButton::clicked, this,
            [this] { guard([&] { finishSplineInput(); }); });
    connect(view, &SketchView::completePrimitive, this, [this] {
        if (tool->currentText() == "Spline")
            guard([&] { finishSplineInput(); });
    });
    connect(splineDegree, &QSpinBox::valueChanged, this, [this] {
        view->setCurveInput(tool->currentText(), clicks, splineDegree->value(),
                            splineClosed->isChecked());
    });
    connect(splineClosed, &QCheckBox::toggled, this, [this] {
        view->setCurveInput(tool->currentText(), clicks, splineDegree->value(),
                            splineClosed->isChecked());
    });
    arcMethod = new QComboBox;
    arcMethod->setObjectName("sketchArcMethod");
    arcMethod->setAccessibleName("Arc method");
    arcMethod->addItems({"Centerpoint Arc", "3 Point Arc", "Tangent Arc"});
    form->addRow("Arc method", arcMethod);
    connect(arcMethod, &QComboBox::currentIndexChanged, this,
            [this](int i) { tool->setCurrentText(i == 0 ? "Arc" : arcMethod->itemText(i)); });
    auto input = [&](QString label, QString id, QString text) {
        auto *i = new QLineEdit(text);
        i->setObjectName(id);
        i->setAccessibleName(label);
        i->setMaxLength(4096);
        form->addRow(label, i);
        return i;
    };
    selectionGroup = new QGroupBox("Selection");
    selectionGroup->setObjectName("selectionProperties");
    auto *selectedForm = new QFormLayout(selectionGroup);
    selectedForm->setRowWrapPolicy(QFormLayout::WrapAllRows);
    selectionTitle = new QLabel;
    selectionTitle->setObjectName("selectedGeometryTitle");
    selectedForm->addRow(selectionTitle);
    auto selectedInput = [&](QString label, QString id) {
        auto *field = new QLineEdit;
        field->setObjectName(id);
        field->setAccessibleName(label);
        field->setMaxLength(4096);
        selectedForm->addRow(label, field);
        return field;
    };
    selectedX = selectedInput("X", "selectedX");
    selectedY = selectedInput("Y", "selectedY");
    selectedZ = selectedInput("Z", "selectedZ");
    selectedZ->setVisible(false);
    selectedRadius = selectedInput("Radius", "selectedRadius");
    selectedWidth = selectedInput("Width", "selectedWidth");
    selectedHeight = selectedInput("Height", "selectedHeight");
    selectedRotation = selectedInput("Rotation (deg)", "selectedRectangleRotation");
    selectedSideAngle = selectedInput("Side angle (deg)", "selectedRectangleSideAngle");
    selectedStart = selectedInput("Start (°)", "selectedStart");
    selectedSweep = selectedInput("Sweep (°)", "selectedSweep");
    selectedControls = new QPlainTextEdit;
    selectedControls->setObjectName("selectedCurveControls");
    selectedControls->setAccessibleName("Control point coordinates, x y per line");
    selectedControls->setMaximumHeight(140);
    selectedForm->addRow("Control points (x y per line)", selectedControls);
    selectedWeights = selectedInput("Spline weights", "selectedCurveWeights");
    selectedKnots = selectedInput("Distinct knots", "selectedCurveKnots");
    selectedMultiplicities = selectedInput("Knot multiplicities", "selectedCurveMultiplicities");
    selectedCurveDegree = new QSpinBox;
    selectedCurveDegree->setObjectName("selectedCurveDegree");
    selectedCurveDegree->setRange(1, 5);
    selectedForm->addRow("Spline degree", selectedCurveDegree);
    applySelection = new QPushButton("Apply changes");
    applySelection->setObjectName("applySelectionProperties");
    removeEntity = new QPushButton("Delete shape");
    removeEntity->setObjectName("deleteSelectedEntity");
    selectedForm->addRow(applySelection);
    selectedForm->addRow(removeEntity);
    form->addRow(selectionGroup);
    lineEditGroup = new QGroupBox("Trim / extend lines");
    lineEditGroup->setObjectName("lineEditProperties");
    auto *editForm = new QFormLayout(lineEditGroup);
    editForm->setRowWrapPolicy(QFormLayout::WrapAllRows);
    editForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    lineEditHelp = new QLabel;
    lineEditHelp->setObjectName("lineEditHelp");
    lineEditHelp->setWordWrap(true);
    editForm->addRow(lineEditHelp);
    lineEditMode = new QComboBox;
    lineEditMode->setObjectName("lineEditMode");
    lineEditMode->addItems(editOperationModes({}));
    editForm->addRow("Method", lineEditMode);
    lineEditSource = new QComboBox;
    lineEditSource->setObjectName("lineEditSource");
    editForm->addRow("Line", lineEditSource);
    lineEditBoundaries = new QListWidget;
    lineEditBoundaries->setObjectName("lineEditBoundaries");
    lineEditBoundaries->setSelectionMode(QAbstractItemView::MultiSelection);
    lineEditBoundaries->setMaximumHeight(110);
    editForm->addRow("Boundaries (select to toggle)", lineEditBoundaries);
    auto editInput = [&](QString label, QString id) {
        auto *field = new QLineEdit("0");
        field->setObjectName(id);
        field->setAccessibleName(label);
        editForm->addRow(label, field);
        return field;
    };
    lineEditX = editInput("Pick X", "lineEditPickX");
    lineEditY = editInput("Pick Y", "lineEditPickY");
    editPick2X = editInput("Second pick X", "lineEditPick2X");
    editPick2Y = editInput("Second pick Y", "lineEditPick2Y");
    // The operations' parameters, keyed by the worker's request field. Lengths are in the
    // document unit and angles in degrees; both are converted when the request is built.
    editMirrorLine = new QComboBox;
    editMirrorLine->setObjectName("sketchEditMirrorLine");
    editForm->addRow("Mirror about", editMirrorLine);
    editMethod = new QComboBox;
    editMethod->setObjectName("sketchEditMethod");
    editMethod->addItems({"Equal distance", "Unequal distance", "Angle distance"});
    editForm->addRow("Chamfer type", editMethod);
    editCaps = new QComboBox;
    editCaps->setObjectName("sketchEditCaps");
    editCaps->addItems({"None", "Line", "Arc"});
    editForm->addRow("Cap ends", editCaps);
    for (auto [key, label, initial] :
         std::initializer_list<std::tuple<const char *, const char *, const char *>>{
             {"radius", "Radius", "5"},
             {"distance", "Distance", "5"},
             {"distance1", "Distance 1", "5"},
             {"distance2", "Distance 2", "3"},
             {"angle", "Angle (deg)", "45"},
             {"count1", "Instances, direction 1", "3"},
             {"spacing1", "Spacing, direction 1", "10"},
             {"angle1", "Angle, direction 1 (deg)", "0"},
             {"count2", "Instances, direction 2", "1"},
             {"spacing2", "Spacing, direction 2", "10"},
             {"angle2", "Angle, direction 2 (deg)", "90"},
             {"count", "Instances", "4"},
             {"sweep", "Total angle (deg)", "360"},
             {"spacing", "Angle between instances (deg)", "90"},
             {"center_x", "Center X", "0"},
             {"center_y", "Center Y", "0"},
             {"delta_x", "Delta X", "10"},
             {"delta_y", "Delta Y", "0"},
             {"base_x", "Base point X", "0"},
             {"base_y", "Base point Y", "0"},
             {"factor", "Scale factor", "2"}}) {
        auto *field = editInput(label, QString("sketchEdit_") + key);
        field->setText(initial);
        editNumbers.insert(key, field);
    }
    for (auto [key, label] : std::initializer_list<std::pair<const char *, const char *>>{
             {"shared_radius", "Equal radius to an existing arc"},
             {"keep_corner", "Keep constrained corners"},
             {"select_chain", "Select chain"},
             {"reverse", "Reverse direction"},
             {"bidirectional", "Bidirectional"},
             {"make_construction", "Make base construction"},
             {"equal_spacing", "Equal spacing"},
             {"display_count", "Display instance count"},
             {"copy", "Keep original (copy)"}}) {
        auto *check = new QCheckBox(label);
        check->setObjectName(QString("sketchEdit_") + key);
        // Equal spacing, Select chain and Display instance count start selected, as in
        // SOLIDWORKS (T3 pages 15 and 33).
        check->setChecked(QString(key) == "equal_spacing" || QString(key) == "select_chain" ||
                          QString(key) == "display_count");
        editForm->addRow(check);
        editChecks.insert(key, check);
        connect(check, &QCheckBox::toggled, this, [this] {
            if (!syncing) {
                clearLineEdit();
                layoutSketchEdit();
            }
        });
    }
    for (auto *combo : {editMirrorLine, editMethod, editCaps})
        connect(combo, &QComboBox::currentIndexChanged, this, [this] {
            if (!syncing) {
                clearLineEdit();
                layoutSketchEdit();
            }
        });
    // Instances to Skip: every instance but the seed, checked when kept. Unchecking one, or
    // clicking a previewed instance on the canvas, skips it.
    editSkip = new QListWidget;
    editSkip->setObjectName("sketchEditSkip");
    editSkip->setMaximumHeight(110);
    editSkip->setToolTip("Uncheck an instance, or click it in the preview, to skip it");
    editForm->addRow("Instances (uncheck to skip)", editSkip);
    connect(editSkip, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (syncing)
            return;
        int index = item->data(Qt::UserRole).toInt();
        if (item->checkState() == Qt::Checked)
            patternSkip.remove(index);
        else
            patternSkip.insert(index);
        clearLineEdit();
    });
    for (auto key : {"count", "count1", "count2"})
        connect(editNumbers[key], &QLineEdit::textChanged, this, [this] {
            if (!syncing)
                refreshSkipList();
        });
    lineEditPreview = new QPushButton("Preview");
    lineEditPreview->setObjectName("previewLineEdit");
    editForm->addRow(lineEditPreview);
    lineEditDisclosure = new QListWidget;
    lineEditDisclosure->setObjectName("lineEditDisclosure");
    lineEditDisclosure->setMaximumHeight(120);
    lineEditDisclosure->setWordWrap(true);
    editForm->addRow("Constraints to remove", lineEditDisclosure);
    lineEditConsent = new QCheckBox("Remove the listed constraints");
    lineEditConsent->setObjectName("lineEditConsent");
    editForm->addRow(lineEditConsent);
    lineEditApply = new QPushButton("Apply to draft");
    lineEditApply->setObjectName("applyLineEdit");
    editForm->addRow(lineEditApply);
    lineEditCancel = new QPushButton("Cancel");
    lineEditCancel->setObjectName("cancelLineEdit");
    editForm->addRow(lineEditCancel);
    form->addRow(lineEditGroup);
    connect(lineEditPreview, &QPushButton::clicked, this,
            [this] { guard([&] { requestLineEdit(); }); });
    connect(lineEditCancel, &QPushButton::clicked, this, [this] {
        // Cancel drops a pending preview; with none pending it closes the operation.
        if (!lineEditBefore.empty() || editOperation.isEmpty()) {
            clearLineEdit();
            return;
        }
        editOperation.clear();
        patternRecord.clear();
        patternSkip.clear();
        lineEditMode->setEnabled(true);
        updateToolFields();
        context->setText("Sketch editing operation closed · draft unchanged");
    });
    connect(lineEditConsent, &QCheckBox::toggled, this, [this] {
        lineEditApply->setEnabled(!lineEditCandidate.empty() && (lineEditDisclosure->count() == 0 ||
                                                                 lineEditConsent->isChecked()));
    });
    connect(lineEditApply, &QPushButton::clicked, this, [this] {
        guard([&] {
            domain::check(editing && !client->outstanding() && !lineEditCandidate.empty() &&
                              sketch::encode(draft) == lineEditBefore,
                          "StaleRevision", "Draft changed; preview the edit again");
            domain::check(lineEditDisclosure->count() == 0 || lineEditConsent->isChecked(),
                          "ConstraintDecisionRequired",
                          "Review and explicitly approve the listed constraint removals");
            auto candidate = sketch::parse(lineEditCandidate);
            auto before = current();
            clearLineEdit();
            draft = std::move(candidate);
            selectedId.clear();
            relationSelectionOrder.clear();
            auto family = patternRecord.isEmpty() ? editOperation : QString("Edit pattern");
            editOperation.clear();
            patternRecord.clear();
            patternSkip.clear();
            lineEditMode->setEnabled(true);
            remember(std::move(before));
            rebuild();
            context->setText((family.isEmpty() ? QString("Line edit") : family) +
                             " applied to draft · Finish Sketch to commit");
        });
    });
    QList<QLineEdit *> editFields{lineEditX, lineEditY, editPick2X, editPick2Y};
    editFields.append(editNumbers.values());
    for (auto *field : editFields)
        connect(field, &QLineEdit::textChanged, this, [this] {
            if (!syncing)
                clearLineEdit();
        });
    for (auto *combo : {lineEditMode, lineEditSource})
        connect(combo, &QComboBox::currentIndexChanged, this, [this, combo] {
            if (!syncing) {
                clearLineEdit();
                // The curves a method takes differ (Power trim and Corner take circles and
                // arcs; the straight-line methods only lines): list them again.
                if (combo == lineEditMode)
                    refreshLineEdit();
                layoutSketchEdit();
            }
        });
    connect(lineEditBoundaries, &QListWidget::itemSelectionChanged, this, [this] {
        if (!syncing)
            clearLineEdit();
    });
    connect(client, &Client::sketchEditPreview, this,
            [this](QCborArray candidate, QCborArray disclosure) {
                if (!editing || lineEditBefore.empty() || sketch::encode(draft) != lineEditBefore)
                    return;
                // Dynamic Mirror while drawing applies its mirror at once, unless it would
                // remove a constraint, which is shown for a decision as usual.
                if (std::exchange(dynamicMirrorRequest, false) && disclosure.empty()) {
                    auto mirrored = sketch::parse(candidate);
                    auto before = current();
                    clearLineEdit();
                    draft = std::move(mirrored);
                    dynamicMirrorApplying = true;
                    remember(std::move(before));
                    dynamicMirrorApplying = false;
                    rebuild();
                    context->setText("Dynamic Mirror · mirrored about the mirror line");
                    return;
                }
                lineEditCandidate = candidate;
                lineEditDisclosure->clear();
                for (auto value : disclosure) {
                    auto m = value.toMap();
                    QStringList operands;
                    for (auto key : {"a", "b", "third"}) {
                        auto id = m.value(QLatin1String(key)).toString();
                        for (int i = 0; i < int(current().entities.size()); ++i)
                            if (current().entities[i].id == id)
                                operands.append(current().entities[i].kind + " " +
                                                QString::number(i + 1));
                    }
                    auto text = m.value("kind").toString() + " · " + operands.join(", ");
                    if (!m.value("expression").toString().isEmpty())
                        text += " · " + m.value("expression").toString();
                    else
                        text += " · " + preciseNumber(m.value("value").toDouble());
                    auto *item = new QListWidgetItem(text, lineEditDisclosure);
                    item->setToolTip(text + " · " + m.value("id").toString());
                    item->setData(Qt::UserRole, m.value("id").toString());
                }
                lineEditConsent->setChecked(false);
                lineEditConsent->setVisible(!disclosure.empty());
                lineEditApply->setEnabled(disclosure.empty());
                for (auto &s : sketch::parse(candidate))
                    if (s.id == current().id)
                        view->showSketch(s, {}, true);
                context->setText(
                    disclosure.empty()
                        ? "Preview only · Apply to draft or cancel"
                        : "Preview only · Review listed constraint removals before Apply");
            });
    connect(applySelection, &QPushButton::clicked, this,
            [this] { guard([&] { applySelected(); }); });
    connect(removeEntity, &QPushButton::clicked, this,
            [this] { guard([&] { deleteSelected(); }); });
    auto *grid = new QCheckBox("Snap to 1 mm grid");
    grid->setObjectName("sketchGrid");
    form->addRow(grid);
    connect(grid, &QCheckBox::toggled, this,
            [this](bool on) { view->setProperty("gridEnabled", on); });
    auto section = [&](QString title, QString id) {
        auto *toggle = new QToolButton;
        toggle->setObjectName(id + "Toggle");
        toggle->setText(title);
        toggle->setAccessibleName(title);
        toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        toggle->setCheckable(true);
        toggle->setArrowType(Qt::RightArrow);
        toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        rootForm->addRow(toggle);
        auto *contents = new QWidget;
        contents->setObjectName(id);
        contents->setProperty("disclosureToggle", id + "Toggle");
        rootForm->addRow(contents);
        contents->hide();
        connect(toggle, &QToolButton::toggled, contents, [=](bool expanded) {
            contents->setVisible(expanded);
            toggle->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        });
        auto *inner = new QFormLayout(contents);
        inner->setContentsMargins(4, 4, 4, 4);
        inner->setRowWrapPolicy(QFormLayout::WrapAllRows);
        return inner;
    };
    form = section("Numeric input", "numericSketchInput");
    x = input("X (display units)", "sketchX", "0");
    y = input("Y (display units)", "sketchY", "0");
    radius = input("Radius (display units)", "sketchRadius", "2");
    start = input("Arc start (degrees)", "sketchStart", "0");
    sweep = input("Arc sweep (degrees)", "sketchSweep", "90");
    construction = new QCheckBox("Construction geometry");
    construction->setObjectName("sketchConstruction");
    form->addRow(construction);
    add = button("Add coordinate / next vertex", "addSketchCoordinate");
    form = section("Relations and expressions", "advancedSketchInput");
    entities = new QListWidget;
    entities->setObjectName("sketchEntities");
    entities->setSelectionMode(QAbstractItemView::ExtendedSelection);
    entities->setMaximumHeight(120);
    form->addRow("Entities (select 1–3)", entities);
    relation = new QComboBox;
    relation->setObjectName("sketchRelation");
    relation->addItems({"Fixed", "Coincident", "Horizontal", "Vertical", "Parallel",
                        "Perpendicular", "Tangent", "Equal", "Length", "Distance", "Angle",
                        "Radius", "Collinear", "Midpoint", "Concentric", "Coradial", "Symmetric",
                        "Intersection"});
    relation->addItem("Merge Points", "Merge");
    relation->addItem("Curve tangent", "CurveTangent");
    relation->addItem("Pierce");
    form->addRow("Constraint", relation);
    value = input("Dimension / expression", "sketchDimension", "10 mm");
    contactParameterA = input("Contact parameter on first curve", "tangentContactA", "0.5");
    contactParameterB = input("Contact parameter on second curve", "tangentContactB", "0.5");
    pierceSource = new QComboBox;
    pierceSource->setObjectName("pierceSource");
    form->addRow("Source in another sketch", pierceSource);
    pierceLower = input("Source parameter from", "pierceLower", "0");
    pierceUpper = input("Source parameter to", "pierceUpper", "1");
    pierceBranch = new QComboBox;
    pierceBranch->setObjectName("pierceBranch");
    form->addRow("Exact intersection choices", pierceBranch);
    repairPierce = button("Repair selected Pierce reference", "repairPierceReference");
    connect(pierceSource, &QComboBox::currentIndexChanged, this, [this] {
        auto source = pierceSource->currentData().toMap();
        pierceLower->setText(QString::number(source.value("lower").toDouble(), 'g', 17));
        pierceUpper->setText(QString::number(source.value("upper").toDouble(), 'g', 17));
        pierceBranch->clear();
    });
    connect(pierceBranch, &QComboBox::activated, this, [this](int row) {
        auto branch = pierceBranch->itemData(row).toMap();
        pierceLower->setText(QString::number(branch.value("lower").toDouble(), 'g', 17));
        pierceUpper->setText(QString::number(branch.value("upper").toDouble(), 'g', 17));
    });
    connect(repairPierce, &QPushButton::clicked, this, [this] {
        guard([&] {
            int row = constraints->currentRow();
            domain::check(row >= 0 && size_t(row) < current().constraints.size() &&
                              current().constraints[row].kind == "Pierce",
                          "InvalidInput", "Select the Pierce relation to repair");
            auto before = current();
            current().constraints[row].reference = pierceReference();
            remember(std::move(before));
            rebuild();
            previewDraft();
        });
    });
    addConstraint = button("Add constraint", "addSketchConstraint");
    constraints = new QListWidget;
    constraints->setObjectName("sketchConstraints");
    constraints->setMaximumHeight(110);
    form->addRow("Constraints", constraints);
    // Existing Relations of the selected entities (T4 p. 18): their status, Delete and
    // Delete All.
    existingRelations = new QListWidget;
    existingRelations->setObjectName("sketchExistingRelations");
    existingRelations->setSelectionMode(QAbstractItemView::ExtendedSelection);
    existingRelations->setMaximumHeight(90);
    form->addRow("Existing relations", existingRelations);
    deleteExisting = button("Delete", "deleteExistingRelation");
    deleteAllExisting = button("Delete All", "deleteAllExistingRelations");
    connect(deleteExisting, &QPushButton::clicked, this, [this] {
        guard([&] {
            QStringList ids;
            for (auto *item : existingRelations->selectedItems())
                ids << item->data(Qt::UserRole).toString();
            domain::check(!ids.empty(), "InvalidInput", "Select an existing relation to delete");
            deleteRelations(ids);
        });
    });
    connect(deleteAllExisting, &QPushButton::clicked, this, [this] {
        guard([&] {
            QStringList ids;
            for (int i = 0; i < existingRelations->count(); ++i)
                ids << existingRelations->item(i)->data(Qt::UserRole).toString();
            domain::check(!ids.empty(), "InvalidInput", "The selection has no relations");
            deleteRelations(ids);
        });
    });
    connect(constraints, &QListWidget::currentRowChanged, this, [this](int row) {
        if (syncing || !editing || draft.empty() || row < 0 ||
            size_t(row) >= current().constraints.size())
            return;
        auto &c = current().constraints[row];
        if (!c.reference)
            return;
        relation->setCurrentText("Pierce");
        QSignalBlocker blocker(pierceSource);
        for (int i = 0; i < pierceSource->count(); ++i) {
            auto source = pierceSource->itemData(i).toMap();
            if (source.value("sketch").toString() == c.reference->sketch &&
                source.value("entity").toString() == c.reference->entity)
                pierceSource->setCurrentIndex(i);
        }
        pierceLower->setText(QString::number(c.reference->lower, 'g', 17));
        pierceUpper->setText(QString::number(c.reference->upper, 'g', 17));
    });
    setDimension = button("Edit selected dimension", "editSketchDimension");
    removeConstraint = button("Delete selected constraint", "deleteSketchConstraint");
    nameExpression =
        input("Named scalar: name = expression", "sketchNameExpression", "Width = 80 mm");
    setName = button("Set named expression", "setSketchName");
    preview = button("Solve preview", "previewSketchButton");
    accept = button("Finish Sketch", "acceptSketchButton");
    cancel = button("Cancel Sketch", "cancelSketchButton");
    for (auto *b : {preview, accept, cancel}) {
        form->removeWidget(b);
    }
    auto *completion = new QHBoxLayout;
    completion->addWidget(accept);
    completion->addWidget(cancel);
    sideLayout->insertLayout(0, completion);
    sideLayout->addWidget(scroll, 1);
    sideLayout->addWidget(preview);
    for (auto *label : controls->findChildren<QLabel *>()) {
        label->setWordWrap(true);
        label->setMinimumWidth(0);
    }

    connect(create, &QPushButton::clicked, this, &SketchPanel::begin);
    connect(edit, &QPushButton::clicked, this, [this] { editSelected(); });
    connect(view, &SketchView::editRequested, this, &SketchPanel::editSelected);
    connect(view, &SketchView::deleteRequested, this, [this] { guard([&] { deleteSelected(); }); });
    connect(sketches, &QComboBox::currentIndexChanged, this, [this] {
        if (!syncing) {
            clearDimensionInput();
            selectedId.clear();
            clicks.clear();
            rebuild();
            view->fit();
        }
    });
    connect(tool, &QComboBox::currentTextChanged, this, [this] {
        relationPopupArmed = false;
        if (relationPopupTimer)
            hideRelationPopup();
        clearDimensionInput();
        clearLineEdit();
        clicks.clear();
        pendingArcJoin.reset();
        resumeLineTool.clear();
        lineContinuationAnchor = false;
        view->setTool(tool->currentText());
        updateToolFields();
        emit toolChanged(tool->currentText());
        if (tool->currentText() == "Smart Dimension") {
            dimensionStage = DimensionStage::Selecting;
            refreshDimensionInput();
        }
    });
    updateToolFields();
    connect(add, &QPushButton::clicked, this, [this] {
        if (view->sizingCircle() || view->sizingArc())
            view->cancelPointerInput();
        guard([&] {
            bool a, b;
            double px = x->text().toDouble(&a), py = y->text().toDouble(&b);
            domain::check(a && b, "InvalidInput", "Numeric coordinates required");
            QString units = property("units").toString();
            addAt({domain::toSI(px, "length", units), domain::toSI(py, "length", units)});
        });
    });
    connect(view, &SketchView::clicked, this, [this](double a, double b) {
        if (editing && tool->currentText() == "Trim / extend") {
            double unit = domain::toSI(1, "length", property("units").toString());
            // Corner keeps the part of each curve clicked: the first click picks on the first
            // curve, the second on the second and previews.
            if (lineEditMode->currentText() == "Corner" && !cornerFirstPick) {
                lineEditX->setText(preciseNumber(a / unit));
                lineEditY->setText(preciseNumber(b / unit));
                cornerFirstPick = true;
                context->setText("Corner · click the part of the second curve to keep");
                return;
            }
            // Power trim, click and move (T3 p. 11): a click on a line end picks it up; the
            // next click is where the end goes, along the line.
            if (lineEditMode->currentText() == "Power trim" && !powerMoveEnd.isEmpty()) {
                auto edit = sketch::fields({{"mode", "Power trim"},
                                            {"source", powerMoveLine},
                                            {"end", powerMoveEnd},
                                            {"to_x", a},
                                            {"to_y", b}});
                powerMoveLine.clear();
                powerMoveEnd.clear();
                view->setInputAnchor(std::nullopt);
                guard([&] { requestLineEdit(edit); });
                return;
            }
            if (lineEditMode->currentText() == "Power trim" && !view->trimPressedEnd().isEmpty()) {
                clearLineEdit();
                powerMoveLine = view->trimPressedEndCurve();
                powerMoveEnd = view->trimPressedEnd();
                view->setInputAnchor(current().entity(powerMoveEnd).point);
                context->setText("Power trim · move the pointer along the line and click to "
                                 "extend or shorten it");
                return;
            }
            if (lineEditMode->currentText() == "Corner") {
                editPick2X->setText(preciseNumber(a / unit));
                editPick2Y->setText(preciseNumber(b / unit));
                cornerFirstPick = false;
            } else {
                lineEditX->setText(preciseNumber(a / unit));
                lineEditY->setText(preciseNumber(b / unit));
            }
            guard([&] { requestLineEdit(); });
            return;
        }
        if (editing && tool->currentText() != "Select / drag")
            guard([&] { addAt({a, b}, true); });
    });
    connect(view, &SketchView::traced, this,
            [this](QString pressed, QString released, QVector<double> trace) {
                if (!editing || tool->currentText() != "Trim / extend")
                    return;
                auto mode = lineEditMode->currentText();
                powerMoveLine.clear();
                powerMoveEnd.clear();
                // Power trim: every curve the gray trace crosses is trimmed there.
                if (mode == "Power trim") {
                    QCborArray points;
                    for (double v : trace)
                        points.append(v);
                    guard([&] {
                        requestLineEdit(
                            sketch::fields({{"mode", "Power trim"}, {"trace", points}}));
                    });
                    return;
                }
                // Trim to closest: a line dragged to another curve extends to it.
                if (mode == "Trim to closest") {
                    if (pressed.isEmpty() || released.isEmpty() || pressed == released ||
                        current().entity(pressed).kind != "Line") {
                        context->setText("Trim to closest · press on a line and release on the "
                                         "curve to extend it to");
                        return;
                    }
                    auto edit = sketch::fields({{"mode", "Trim to closest"},
                                                {"source", pressed},
                                                {"boundaries", QCborArray{released}},
                                                {"to_x", trace[trace.size() - 2]},
                                                {"to_y", trace.back()}});
                    guard([&] { requestLineEdit(edit); });
                    return;
                }
                context->setText(mode + " · click the part to trim");
            });
    connect(view, &SketchView::circleCreated, this, [this](double a, double b, double radius) {
        if (editing && tool->currentText() == "Circle")
            guard([&] {
                auto candidate = current();
                QString center;
                candidate.snap({a, b}, 1e-10, 0, &center);
                if (center.isEmpty())
                    center = candidate.point({a, b}, construction->isChecked());
                candidate.circle(center, radius, construction->isChecked());
                candidate.validate();
                auto before = current();
                current() = std::move(candidate);
                remember(std::move(before));
                rebuild();
            });
    });
    connect(view, &SketchView::arcCreated, this,
            [this](double a, double b, double radius, double start, double sweep) {
                if (editing &&
                    (tool->currentText() == "Arc" || tool->currentText() == "3 Point Arc"))
                    guard([&] {
                        auto candidate = current();
                        QString center;
                        candidate.snap({a, b}, 1e-10, 0, &center);
                        if (center.isEmpty())
                            center = candidate.point({a, b}, construction->isChecked());
                        auto arc =
                            candidate.arc(center, radius, start, sweep, construction->isChecked());
                        joinArcEnd(candidate, arc, 0);
                        joinArcEnd(candidate, arc, 1);
                        candidate.validate();
                        auto before = current();
                        current() = std::move(candidate);
                        remember(std::move(before));
                        rebuild();
                    });
            });
    connect(view, &SketchView::tangentTransition, this, &SketchPanel::beginLineArc);
    connect(view, &SketchView::chainEnded, this, &SketchPanel::endChain);
    connect(view, &SketchView::lineArcToggled, this, [this] {
        if (!editing || committing)
            return;
        if (tool->currentText() == "Tangent Arc") {
            if (!resumeLineTool.isEmpty())
                guard([&] { resumeLineChain(transitionSource.first, transitionSource.second); });
        } else if (auto end = view->chainEnd())
            beginLineArc(end->first, end->second);
    });
    connect(view, &SketchView::arcJoined, this,
            [this](double a, double b, double radius, double start, double sweep, QString source,
                   int ownEnd, int sourceEnd, bool normal) {
                if (editing && tool->currentText() == "Tangent Arc")
                    guard([&] {
                        auto candidate = current();
                        candidate.entity(source);
                        auto center = candidate.point({a, b}, construction->isChecked());
                        auto arc =
                            candidate.arc(center, radius, start, sweep, construction->isChecked());
                        sketch::Constraint relation;
                        relation.kind = normal ? "ArcNormal" : "ArcTangent";
                        relation.a = arc;
                        relation.b = source;
                        relation.value = ownEnd;
                        relation.second = sourceEnd;
                        candidate.constraints.push_back(relation);
                        joinArcEnd(candidate, arc, 1 - ownEnd);
                        candidate.validate();
                        auto before = current();
                        current() = std::move(candidate);
                        remember(std::move(before));
                        rebuild();
                        if (!resumeLineTool.isEmpty())
                            resumeLineChain(arc, 1 - ownEnd);
                    });
            });
    connect(view, &SketchView::selected, this, &SketchPanel::selectEntity);
    connect(view, &SketchView::selectionToggled, this, &SketchPanel::toggleEntity);
    // CM-262: a canvas pick arms the pop-up relation toolbar; the handlers above have
    // already updated the selection when these run.
    relationPopupTimer = new QTimer(this);
    relationPopupTimer->setSingleShot(true);
    relationPopupTimer->setInterval(400);
    connect(relationPopupTimer, &QTimer::timeout, this, &SketchPanel::showRelationPopup);
    connect(view, &SketchView::selected, this, &SketchPanel::armRelationPopup);
    connect(view, &SketchView::selectionToggled, this, &SketchPanel::armRelationPopup);
    connect(view, &SketchView::canceled, this, &SketchPanel::hideRelationPopup);
    view->installEventFilter(this);
    connect(view, &SketchView::dragStarted, this, [this](QString, double x, double y) {
        // A sketch edit preview is on the canvas (or pending): the draft is not dragged.
        if (editing && lineEditBefore.empty()) {
            dragFeedback.clear();
            clearInference();
            gestureBefore = current();
            gestureAllBefore = sketch::encode(draft);
            gesturePreview.clear();
            gestureIsWorker = gestureFinishing = false;
            gestureError.clear();
            gestureOrigin = {x, y};
        }
    });
    connect(view, &SketchView::dimensionEditRequested, this,
            [this](QString id) { openDimensionEditor(id); });
    connect(view, &SketchView::dimensionPicked, this,
            [this](QString id, double x, double y) { pickDimension(id, {x, y}); });
    connect(view, &SketchView::dragged, this, [this](QString id, double x, double y) {
        if (!editing)
            return;
        if (is3D) {
            try {
                const auto &pt = currentSpatial().entity(id).point;
                sketch::Vec3 target;
                if (activeSpatialPlane == "YZ")
                    target = {pt[0], x, y};
                else if (activeSpatialPlane == "ZX")
                    target = {y, pt[1], x};
                else
                    target = {x, y, pt[2]};
                dragSpatialEntity(id, target);
            } catch (...) {
            }
            return;
        }
        if (!gestureBefore || gestureFinishing)
            return;
        if (x == gestureOrigin.x && y == gestureOrigin.y)
            return;
        if (convertedMember(id)) {
            context->setText(convertedReadOnly);
            return;
        }
        gestureIsWorker = true;
        gesturePreview.clear();
        auto interaction = fields({{"kind", "Drag"},
                                   {"sketch", gestureBefore->id},
                                   {"entity", id},
                                   {"from", QCborArray{gestureOrigin.x, gestureOrigin.y}},
                                   {"to", QCborArray{x, y}}});
        client->projectCommand("PreviewSketches", fields({{"sketches", gestureAllBefore},
                                                          {"interaction", interaction}}));
    });
    connect(view, &SketchView::dragCanceled, this, &SketchPanel::cancelGesture);
    connect(view, &SketchView::dragFinished, this, [this] {
        gestureFinishing = gestureBefore.has_value();
        finishGesture();
    });
    connect(client, &Client::changed, this, &SketchPanel::finishGesture);
    connect(client, &Client::changed, this, [this] {
        if (smartDimensionActive() && !client->ready()) {
            clearDimensionInput();
            setTool("Select / drag");
        }
    });
    connect(entities, &QListWidget::itemSelectionChanged, this, [this] {
        if (syncing)
            return;
        auto selected = entities->selectedItems();
        QStringList ids;
        for (auto *item : selected)
            ids.append(item->data(Qt::UserRole).toString());
        relationSelectionOrder.removeIf([&](const auto &id) { return !ids.contains(id); });
        for (auto id : ids)
            if (!relationSelectionOrder.contains(id))
                relationSelectionOrder.append(id);
        updateRelations();
        refreshExistingRelations();
        selectedId = selected.empty() ? QString() : selected.first()->data(Qt::UserRole).toString();
        if (is3D)
            view->setSpatialDrawing(currentSpatial());
        else
            view->showSketch(current(), selectedId, editing);
        view->setSelectedIds(relationSelectionOrder);
        updateSelection();
        if (!editOperation.isEmpty() && lineEditBefore.empty())
            takeEditSelection();
        emit selectionChanged();
    });
    connect(preview, &QPushButton::clicked, this, &SketchPanel::previewDraft);
    auto *repairSupports = new QPushButton("Repair supports in this sketch draft");
    repairSupports->setObjectName("sketchRepairSupports");
    rootForm->addRow(repairSupports);
    repairSupports->hide();
    connect(client, &Client::changed, this, [this, repairSupports] {
        repairSupports->setVisible(editing &&
                                   supportDocument.contains(QStringLiteral("model_supports")));
        // A refused Finish Sketch (the worker idle in Failed) ends the commit and leaves the
        // draft open: that is when the repair is needed. The handler that clears `committing`
        // may run after this one, so the refusal is read here too.
        bool refused = !client->outstanding() && client->state().phase == Phase::Failed;
        repairSupports->setEnabled(editing && !client->outstanding() && (!committing || refused));
    });
    // CM1-D: Convert Entities while sketching. Model edges, vertices and faces are picked
    // through the overlay (MainWindow routes the clicks it does not use to the 3D view); this
    // converts them into the edited sketch.
    auto *convertPicks = new QPushButton("Convert Entities");
    convertPicks->setObjectName("sketchConvertEntities");
    convertPicks->setToolTip("Convert the model edges, vertices and faces picked in the graphics "
                             "area (Ctrl/Cmd-click adds) into this sketch");
    rootForm->addRow(convertPicks);
    convertPicks->hide();
    auto updateConvert = [this, convertPicks] {
        convertPicks->setVisible(editing && !is3D);
        convertPicks->setEnabled(editing && !is3D && !client->outstanding() && !committing);
    };
    connect(client, &Client::changed, this, updateConvert);
    // A Convert Entities applied while sketching committed the draft; edit it again.
    connect(client, &Client::changed, this, [this] {
        if (!resumeEditing.isEmpty())
            QTimer::singleShot(0, this, &SketchPanel::resumeEdit);
    });
    connect(this, &SketchPanel::editingChanged, this, updateConvert);
    connect(convertPicks, &QPushButton::clicked, this, &SketchPanel::convertEntitiesRequested);
    connect(repairSupports, &QPushButton::clicked, this, [this] {
        guard([&] {
            auto model = model::editSupportedSketches(supportDocument, sketch::encode(draft));
            SupportEditor dialog(client, supportDocument, this, {}, model);
            dialog.exec();
        });
    });
    connect(accept, &QPushButton::clicked, this, [this] {
        if (is3D) {
            guard([&] {
                currentSpatial().validate();
                auto payload =
                    fields({{"model", model::editSupportedSpatialSketches(
                                          supportDocument, sketch::encodeSpatial(draftSpatial))
                                          .map()}});
                committing = true;
                client->projectCommand("SetModelSupports", payload);
            });
            return;
        }
        if (!lineEditBefore.empty()) {
            context->setText("Apply or cancel the line edit preview before finishing");
            return;
        }
        if (view->sizingCircle() || view->sizingArc()) {
            context->setText("Finish or cancel the circle/arc before accepting");
            return;
        }
        if (!clicks.empty() && tool->currentText() != "Polyline" && !lineContinuationAnchor) {
            context->setText("Complete the second vertex before accepting");
            return;
        }
        guard([&] {
            auto payload =
                supportDocument.contains(QStringLiteral("model_supports"))
                    ? fields({{"model",
                               model::editSupportedSketches(supportDocument, sketch::encode(draft))
                                   .map()}})
                    : fields({{"sketches", sketch::encode(draft)}});
            committing = true;
            clearInference();
            client->projectCommand(supportDocument.contains(QStringLiteral("model_supports"))
                                       ? "SetModelSupports"
                                       : "SetSketches",
                                   payload);
        });
    });
    connect(cancel, &QPushButton::clicked, this, &SketchPanel::discard);
    connect(view, &SketchView::canceled, this, &SketchPanel::cancelInput);
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, &SketchPanel::cancelInput);
    auto *paneEscape = new QShortcut(QKeySequence(Qt::Key_Escape), propertyPane);
    paneEscape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(paneEscape, &QShortcut::activated, this, &SketchPanel::cancelInput);
    connect(client, &Client::sketchPreview, this, [this](QCborArray a) {
        if (editing && !dimensionEditing) {
            if (inferencePending) {
                inferenceReceived = a;
                return;
            }
            if (gestureBefore && gestureIsWorker) {
                gesturePreview = a;
                return;
            }
            draft = sketch::parse(a);
            rebuild();
        }
    });
    connect(client, &Client::modelSupportsPreview, this, [this](QCborMap result) {
        if (editing && is3D && supportPreviewPending) {
            supportPreviewPending = false;
            const auto solved = sketch::parseSpatial(result.value("spatial_sketches").toArray());
            for (const auto &sketch : solved)
                if (sketch.id == currentSpatial().id) {
                    currentSpatial() = sketch;
                    refreshSpatial();
                    break;
                }
            context->setText("Exact 3D sketch preview ready");
            return;
        }
        if (editing && supportPreviewPending && !dimensionEditing &&
            supportDocument.contains(QStringLiteral("model_supports"))) {
            supportPreviewPending = false;
            // Rebuilt descendants are display results, not user edits to their base definitions.
            auto solved = sketch::parse(result.value("sketches").toArray());
            for (auto &sketch : solved)
                if (sketch.id == sketchId())
                    for (auto &editable : draft)
                        if (editable.id == sketch.id)
                            editable = sketch;
            rebuild();
            context->setText("Exact associated-model preview · Finish Sketch rebuilds and commits "
                             "descendants atomically");
        }
    });
    connect(client, &Client::sketchDiagnosed, this, [this](QCborArray diagnostics) {
        if (!editing || draft.empty() || dimensionEditing)
            return;
        if (inferencePending) {
            completeInference(diagnostics);
            return;
        }
        if (gestureBefore && gestureIsWorker) {
            bool valid = !gesturePreview.empty();
            QStringList messages;
            for (auto item : diagnostics) {
                auto diagnostic = item.toMap();
                valid = valid && diagnostic.value("valid").toBool();
                messages << diagnostic.value("status").toString() + " " +
                                diagnostic.value("message").toString();
            }
            if (valid) {
                draft = sketch::parse(gesturePreview);
                gestureError.clear();
                view->showSketch(current(), selectedId, true);
                updateSelection();
            } else {
                gestureError = messages.join("; ");
                context->setText("Last valid drag retained: " + gestureError);
            }
            return;
        }
        for (auto item : diagnostics) {
            auto d = item.toMap();
            if (d.value("sketch_id").toString() != current().id)
                continue;
            if (d.contains(QStringLiteral("reference_candidates"))) {
                QSignalBlocker blocker(pierceBranch);
                pierceBranch->clear();
                for (auto choice : d.value("reference_candidates").toArray()) {
                    auto branch = choice.toMap();
                    double unit = domain::toSI(1, "length", property("units").toString());
                    pierceBranch->addItem(QString("t=%1 · (%2, %3) %4")
                                              .arg(branch.value("parameter").toDouble(), 0, 'g', 8)
                                              .arg(branch.value("x").toDouble() / unit, 0, 'g', 8)
                                              .arg(branch.value("y").toDouble() / unit, 0, 'g', 8)
                                              .arg(property("units").toString()),
                                          branch.toVariantMap());
                    for (int i = 0; i < int(current().constraints.size()); ++i)
                        if (current().constraints[i].id == branch.value("constraint").toString())
                            constraints->setCurrentRow(i);
                }
            }
            QStringList conflict, redundant;
            for (auto id : d.value("conflicting").toArray())
                conflict.append(id.toString());
            for (auto id : d.value("redundant").toArray())
                redundant.append(id.toString());
            conflictingRelations = QSet<QString>(conflict.begin(), conflict.end());
            redundantRelations = QSet<QString>(redundant.begin(), redundant.end());
            refreshExistingRelations();
            for (int i = 0; i < constraints->count(); ++i) {
                auto *row = constraints->item(i);
                auto id = current().constraints[i].id;
                row->setToolTip(id);
                if (conflict.contains(id)) {
                    row->setText("Conflict · " + row->text());
                    row->setBackground(QColor(180, 65, 65));
                } else if (redundant.contains(id)) {
                    row->setText("Redundant · " + row->text());
                    row->setBackground(QColor(150, 125, 45));
                }
            }
        }
    });
    connect(client, &Client::projectChanged, this, [this] {
        if (is3D && committing) {
            committing = false;
            discard();
        }
    });
    connect(client, &Client::changed, this, [this] {
        bool idle = client->ready() && !client->outstanding();
        if (idle && client->state().phase == Phase::Failed) {
            committing = false;
            supportPreviewPending = false;
            // A line edit preview the worker refused left no candidate: nothing is pending, so
            // Finish Sketch is not held back by it. The refusal message stays shown.
            if (!lineEditBefore.empty() && lineEditCandidate.empty()) {
                lineEditBefore.clear();
                lineEditApply->setEnabled(false);
                dynamicMirrorRequest = false;
            }
        }
        for (auto *b : {add, addConstraint, setDimension, removeConstraint, setName})
            b->setEnabled(editing && idle);
        view->setEnabled(idle || (editing && gestureBefore && !gestureFinishing));
        updateRelations();
        updateSelection();
        cancel->setEnabled(editing && !committing);
        preview->setEnabled(editing && idle);
        accept->setEnabled(editing && idle);
        if (editing && !gestureError.isEmpty())
            context->setText("Last valid drag retained: " + gestureError);
        else if (editing && idle && !dragFeedback.isEmpty())
            context->setText(dragFeedback);
        else if (client->state().phase == Phase::Failed)
            context->setText(client->state().message);
        else
            context->setText(editing ? sketches->currentText() + " · Editing"
                                     : client->state().message);
        if (idle && !dynamicMirrorPending.isEmpty())
            sendDynamicMirror();
    });
    connect(relation, &QComboBox::currentTextChanged, this, [this] { updateRelations(); });
    connect(addConstraint, &QPushButton::clicked, this, [this] { guard([&] { addRelation(); }); });
    connect(removeConstraint, &QPushButton::clicked, this, [this] {
        guard([&] {
            int at = constraints->currentRow();
            if (editing && at >= 0) {
                auto before = current(), candidate = before;
                auto id = candidate.constraints[at].id;
                for (auto &g : candidate.groups)
                    domain::check(!g.relations.contains(id), "ConstructionRelation",
                                  "This relation preserves a rectangle construction. Edit or "
                                  "delete the construction instead.");
                candidate.constraints.erase(candidate.constraints.begin() + at);
                candidate.validate();
                current() = std::move(candidate);
                remember(std::move(before));
                rebuild();
            }
        });
    });
    connect(setDimension, &QPushButton::clicked, this, [this] {
        guard([&] {
            int at = constraints->currentRow();
            domain::check(editing && at >= 0, "InvalidInput",
                          "Select a dimension in an active edit");
            domain::check(sketch::dimensional(current().constraints[at].kind), "InvalidInput",
                          "Select a dimensional constraint");
            domain::check(
                current().constraints[at].driving, "InvalidInput",
                "Reference dimensions are readouts; double-click the label to change mode");
            auto before = current();
            current().constraints[at].expression = value->text();
            remember(std::move(before));
            rebuild();
        });
    });
    connect(setName, &QPushButton::clicked, this, [this] {
        guard([&] {
            auto parts = nameExpression->text().split('=');
            domain::check(parts.size() == 2, "InvalidInput", "Use name = expression");
            auto before = current();
            current().names.insert(parts[0].trimmed(), parts[1].trimmed());
            remember(std::move(before));
            rebuild();
        });
    });
    auto *enter = new QShortcut(QKeySequence(Qt::Key_Return), this);
    enter->setContext(Qt::WidgetWithChildrenShortcut);
    connect(enter, &QShortcut::activated, this, [this] {
        if (focusWidget() == view && editing && !client->outstanding()) {
            if (tool->currentText() == "Spline" && !clicks.empty())
                guard([&] { finishSplineInput(); });
            else if (client->state().phase == Phase::PreviewReady)
                accept->click();
        }
    });
    setVisible(false);
}
void SketchPanel::cancelGesture() {
    if (!gestureBefore)
        return;
    draft = sketch::parse(gestureAllBefore);
    gestureBefore.reset();
    gestureAllBefore.clear();
    gesturePreview.clear();
    gestureFinishing = gestureIsWorker = false;
    gestureError.clear();
    dragFeedback.clear();
    client->discardSketchPreview();
    rebuild();
}
void SketchPanel::finishGesture() {
    if (!gestureFinishing || !gestureBefore || client->outstanding())
        return;
    auto before = *gestureBefore;
    bool worker = gestureIsWorker;
    auto error = gestureError;
    if (!worker && !error.isEmpty())
        draft = sketch::parse(gestureAllBefore);
    gestureBefore.reset();
    gestureAllBefore.clear();
    gesturePreview.clear();
    gestureFinishing = gestureIsWorker = false;
    gestureError.clear();
    bool changed = before.map() != current().map();
    remember(std::move(before));
    rebuild();
    if (!error.isEmpty())
        dragFeedback = "Last valid drag retained: " + error;
    else if (worker && client->state().phase == Phase::PreviewReady)
        dragFeedback =
            "Constrained drag preview · driving constraints retained · Finish Sketch to commit";
    if (!dragFeedback.isEmpty())
        context->setText(dragFeedback);
    if (changed && !worker)
        previewDraft();
}
void SketchPanel::guard(std::function<void()> f) {
    dragFeedback.clear();
    try {
        f();
    } catch (const std::exception &e) {
        context->setText(QString("Invalid draft: ") + e.what());
    }
}
sketch::Sketch &SketchPanel::current() {
    auto &s = editing ? draft : accepted;
    domain::check(!s.empty(), "InvalidInput", "Create or select a sketch");
    return s[std::clamp(sketches->currentIndex(), 0, int(s.size() - 1))];
}
sketch::SpatialSketch &SketchPanel::currentSpatial() {
    auto &s = editing ? draftSpatial : acceptedSpatial;
    domain::check(!s.empty(), "InvalidInput", "Create or select a 3D sketch");
    return s.back();
}
const sketch::SpatialSketch &SketchPanel::currentSpatial() const {
    const auto &s = editing ? draftSpatial : acceptedSpatial;
    domain::check(!s.empty(), "InvalidInput", "Create or select a 3D sketch");
    return s.back();
}
void SketchPanel::rememberSpatial(const sketch::SpatialSketch &before) {
    draftSpatialUndo.push_back(before);
    draftSpatialRedo.clear();
}
void SketchPanel::install(QCborMap d, bool idle) {
    supportDocument = d;
    setProperty("units", d.value("units").toString());
    propertyPane->findChild<QToolButton *>("numericSketchInputToggle")
        ->setText("Numeric input" + (d.value("units").toString().isEmpty()
                                         ? QString()
                                         : " · " + d.value("units").toString()));
    bool changed = document != d.value("id").toString() || revision != client->state().revision ||
                   workerEpoch != client->state().epoch;
    if (changed) {
        clearDimensionInput();
        if (tool->currentText() == "Smart Dimension")
            tool->setCurrentText("Select / drag");
        document = d.value("id").toString();
        revision = client->state().revision;
        workerEpoch = client->state().epoch;
        gestureBefore.reset();
        gestureAllBefore.clear();
        gesturePreview.clear();
        gestureFinishing = gestureIsWorker = false;
        gestureError.clear();
        dragFeedback.clear();
        draftUndo.clear();
        draftRedo.clear();
        draftSpatialUndo.clear();
        draftSpatialRedo.clear();
        spatialProposals.clear();
        clearInference();
        clearLineEdit();
        view->cancelPointerInput();
        committing = false;
        accepted = sketch::parse(d.value("sketches").toArray());
        draft = accepted;
        if (d.contains(QStringLiteral("model_supports"))) {
            auto sup = model::SupportDefinition::parse(d.value("model_supports").toMap());
            acceptedSpatial = sketch::parseSpatial(sup.spatial_sketches);
        } else {
            acceptedSpatial.clear();
        }
        draftSpatial = acceptedSpatial;
        editing = false;
        relationPopupArmed = false;
        if (relationPopupTimer)
            hideRelationPopup();
        is3D = false;
        pendingArcJoin.reset();
        resumeLineTool.clear();
        lineContinuationAnchor = false;
        clicks.clear();
        selectedId.clear();
        relationSelectionOrder.clear();
        rebuild();
    }
    setProperty("units", d.value("units").toString());
    view->setProperty("units", d.value("units").toString());
    if (!editing) {
        if (d.contains(QStringLiteral("model_supports"))) {
            auto sup = model::SupportDefinition::parse(d.value("model_supports").toMap());
            acceptedSpatial = sketch::parseSpatial(sup.spatial_sketches);
        } else {
            acceptedSpatial.clear();
        }
        draftSpatial = acceptedSpatial;
        QStringList labels;
        for (auto item : d.value("sketch_diagnostics").toArray()) {
            auto m = item.toMap();
            labels.append(m.value("status").toString() + " · DOF " +
                          QString::number(m.value("freedom").toInteger()) + " · " +
                          QString::number(m.value("redundant").toArray().size()) +
                          " redundant constraints");
        }
        context->setText(labels.isEmpty() ? "Create a planar sketch" : labels.join("\n"));
    }
    create->setEnabled(idle && !editing);
    edit->setEnabled(idle && !editing && !accepted.empty() && selectionEditable());
    plane->setEnabled(!editing);
    sketches->setEnabled(!editing);
    preview->setEnabled(idle && editing);
    accept->setEnabled(idle && editing);
    cancel->setEnabled(editing && !committing);
}
void SketchPanel::begin() {
    if (editing)
        return;
    view->cancelPointerInput();
    pendingArcJoin.reset();
    resumeLineTool.clear();
    lineContinuationAnchor = false;
    draft = accepted;
    selectedId.clear();
    sketch::Sketch s;
    s.name = "Sketch" + QString::number(draft.size() + 1);
    if (plane->currentText() == "XZ")
        s.frame = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
    if (plane->currentText() == "YZ")
        s.frame = {{0, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    draft.push_back(s);
    editing = true;
    is3D = false;
    draftUndo.clear();
    draftRedo.clear();
    clicks.clear();
    tool->setCurrentText("Select / drag");
    rebuild();
    sketches->setCurrentIndex(int(draft.size() - 1));
    rebuild();
    emit editingChanged();
}
void SketchPanel::begin3D(QString editId) {
    if (editing)
        return;
    view->cancelPointerInput();
    draftSpatial = acceptedSpatial;
    selectedId.clear();
    spatialProposals.clear();
    is3D = true;
    editing = true;
    if (!editId.isEmpty()) {
        auto it = std::find_if(draftSpatial.begin(), draftSpatial.end(),
                               [&](const auto &s) { return s.id == editId; });
        if (it != draftSpatial.end()) {
            auto found = *it;
            draftSpatial.erase(it);
            draftSpatial.push_back(found);
        }
    } else {
        sketch::SpatialSketch s;
        s.name = "3DSketch" + QString::number(draftSpatial.size() + 1);
        s.activePlane = "XY";
        draftSpatial.push_back(s);
    }
    activeSpatialPlane =
        currentSpatial().activePlane.isEmpty() ? QString("XY") : currentSpatial().activePlane;
    spatialActivePlane->blockSignals(true);
    spatialActivePlane->setCurrentText(activeSpatialPlane);
    spatialActivePlane->blockSignals(false);
    view->set3D(true);
    view->setActivePlane(activeSpatialPlane);
    spatialActivePlane->setVisible(true);
    if (selectedZ)
        selectedZ->setVisible(true);
    applySpatialProposalBtn->setVisible(true);
    spatialProposalsList->setVisible(true);
    plane->setVisible(false);
    sketches->setVisible(false);
    tool->setCurrentText("Line");
    clicks.clear();
    refreshSpatial();
    emit editingChanged();
}
void SketchPanel::switchActivePlane() {
    if (!is3D)
        return;
    if (activeSpatialPlane == "XY")
        setActiveSpatialPlane("YZ");
    else if (activeSpatialPlane == "YZ")
        setActiveSpatialPlane("ZX");
    else
        setActiveSpatialPlane("XY");
}
void SketchPanel::setActiveSpatialPlane(const QString &p) {
    if (!is3D)
        return;
    activeSpatialPlane = p;
    currentSpatial().activePlane = p;
    spatialActivePlane->blockSignals(true);
    spatialActivePlane->setCurrentText(p);
    spatialActivePlane->blockSignals(false);
    view->setActivePlane(p);
    refreshSpatial();
}
void SketchPanel::refreshSpatial() {
    if (!is3D || draftSpatial.empty())
        return;
    view->setSpatialDrawing(currentSpatial());
    bool hasConflict = false;
    QString conflictMsg;
    QSet<QString> alongX, alongY, alongZ;
    for (const auto &c : currentSpatial().constraints) {
        if (c.kind == "AlongX") {
            if (alongY.contains(c.a) || alongZ.contains(c.a)) {
                hasConflict = true;
                conflictMsg = "Conflicting axis constraints on " + c.a;
            }
            alongX.insert(c.a);
        } else if (c.kind == "AlongY") {
            if (alongX.contains(c.a) || alongZ.contains(c.a)) {
                hasConflict = true;
                conflictMsg = "Conflicting axis constraints on " + c.a;
            }
            alongY.insert(c.a);
        } else if (c.kind == "AlongZ") {
            if (alongX.contains(c.a) || alongY.contains(c.a)) {
                hasConflict = true;
                conflictMsg = "Conflicting axis constraints on " + c.a;
            }
            alongZ.insert(c.a);
        }
    }
    if (hasConflict) {
        context->setText("Conflict in 3D sketch: " + conflictMsg);
    } else {
        context->setText("3D Sketch · " + QString::number(currentSpatial().entities.size()) +
                         " entities · " + QString::number(currentSpatial().constraints.size()) +
                         " constraints");
    }
    QSignalBlocker blockE(entities);
    entities->clear();
    for (const auto &e : currentSpatial().entities) {
        auto *item = new QListWidgetItem(e.kind + " (" + e.id + ")");
        item->setData(Qt::UserRole, e.id);
        entities->addItem(item);
        if (e.id == selectedId)
            item->setSelected(true);
    }
    QSignalBlocker blockC(constraints);
    constraints->clear();
    double u = domain::toSI(1, "length", property("units").toString());
    for (const auto &c : currentSpatial().constraints) {
        QString desc = c.kind + ": " + c.a;
        if (!c.b.isEmpty())
            desc += ", " + c.b;
        if (c.kind == "Distance")
            desc += " = " + preciseNumber(c.value / u) + " " + property("units").toString();
        auto *item = new QListWidgetItem(desc);
        constraints->addItem(item);
    }
    proposeSpatialRelations();
    accept->setEnabled(editing && !hasConflict);
}
void SketchPanel::proposeSpatialRelations() {
    spatialProposals.clear();
    spatialProposalsList->clear();
    if (!is3D || draftSpatial.empty()) {
        applySpatialProposalBtn->setEnabled(false);
        return;
    }
    const auto &sp = currentSpatial();
    auto hasConstraint = [&](const QString &kind, const QString &a) {
        for (const auto &c : sp.constraints) {
            if (c.kind == kind && c.a == a)
                return true;
        }
        return false;
    };
    for (const auto &e : sp.entities) {
        if (e.kind == "Line") {
            try {
                auto p1 = sp.entity(e.a).point;
                auto p2 = sp.entity(e.b).point;
                sketch::Vec3 d = {p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2]};
                double len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                if (len > 1e-6) {
                    d[0] /= len;
                    d[1] /= len;
                    d[2] /= len;
                    if (std::abs(d[1]) < 0.08 && std::abs(d[2]) < 0.08 &&
                        !hasConstraint("AlongX", e.id)) {
                        sketch::SpatialConstraint prop;
                        prop.kind = "AlongX";
                        prop.a = e.id;
                        spatialProposals.push_back(prop);
                    }
                    if (std::abs(d[0]) < 0.08 && std::abs(d[2]) < 0.08 &&
                        !hasConstraint("AlongY", e.id)) {
                        sketch::SpatialConstraint prop;
                        prop.kind = "AlongY";
                        prop.a = e.id;
                        spatialProposals.push_back(prop);
                    }
                    if (std::abs(d[0]) < 0.08 && std::abs(d[1]) < 0.08 &&
                        !hasConstraint("AlongZ", e.id)) {
                        sketch::SpatialConstraint prop;
                        prop.kind = "AlongZ";
                        prop.a = e.id;
                        spatialProposals.push_back(prop);
                    }
                    if (std::abs(d[0]) < 0.08 && !hasConstraint("ParallelYZ", e.id) &&
                        !hasConstraint("AlongY", e.id) && !hasConstraint("AlongZ", e.id)) {
                        sketch::SpatialConstraint prop;
                        prop.kind = "ParallelYZ";
                        prop.a = e.id;
                        spatialProposals.push_back(prop);
                    }
                    if (std::abs(d[1]) < 0.08 && !hasConstraint("ParallelZX", e.id) &&
                        !hasConstraint("AlongX", e.id) && !hasConstraint("AlongZ", e.id)) {
                        sketch::SpatialConstraint prop;
                        prop.kind = "ParallelZX";
                        prop.a = e.id;
                        spatialProposals.push_back(prop);
                    }
                }
            } catch (...) {
            }
        }
    }
    for (int i = 0; i < int(spatialProposals.size()); ++i) {
        auto *item =
            new QListWidgetItem(spatialProposals[i].kind + " (" + spatialProposals[i].a + ")");
        item->setData(Qt::UserRole, i);
        spatialProposalsList->addItem(item);
    }
    applySpatialProposalBtn->setEnabled(!spatialProposals.empty());
    if (!spatialProposals.empty() && spatialProposalsList->currentRow() < 0)
        spatialProposalsList->setCurrentRow(0);
}
void SketchPanel::applySpatialProposal(int index) {
    if (!is3D || spatialProposals.empty())
        return;
    if (index < 0)
        index = spatialProposalsList->currentRow();
    if (index < 0)
        index = 0;
    if (index >= 0 && index < int(spatialProposals.size())) {
        rememberSpatial(currentSpatial());
        currentSpatial().constraints.push_back(spatialProposals[index]);
        refreshSpatial();
    }
}
void SketchPanel::addSpatialRelation(QString kind) {
    if (!is3D)
        return;
    rememberSpatial(currentSpatial());
    sketch::SpatialConstraint c;
    c.kind = kind;
    if (relationSelectionOrder.size() == 1) {
        c.a = relationSelectionOrder[0];
    } else if (relationSelectionOrder.size() >= 2) {
        c.a = relationSelectionOrder[0];
        c.b = relationSelectionOrder[1];
        if (relationSelectionOrder.size() >= 3)
            c.third = relationSelectionOrder[2];
    }
    currentSpatial().constraints.push_back(c);
    refreshSpatial();
}
void SketchPanel::addSpatialDimension(double val, bool driving) {
    if (!is3D)
        return;
    rememberSpatial(currentSpatial());
    sketch::SpatialConstraint c;
    c.kind = "Distance";
    double u = domain::toSI(1, "length", property("units").toString());
    c.value = val * u;
    c.driving = driving;
    if (relationSelectionOrder.size() == 1) {
        c.a = relationSelectionOrder[0];
    } else if (relationSelectionOrder.size() >= 2) {
        c.a = relationSelectionOrder[0];
        c.b = relationSelectionOrder[1];
    }
    currentSpatial().constraints.push_back(c);
    refreshSpatial();
}
void SketchPanel::dragSpatialEntity(QString id, sketch::Vec3 target) {
    if (!is3D || !editing)
        return;
    try {
        auto &ent = currentSpatial().entity(id);
        if (ent.kind == "Point") {
            ent.point = target;
            view->setSpatialDrawing(currentSpatial());
        }
    } catch (...) {
    }
}
void SketchPanel::discard() {
    if (!editing || committing)
        return;
    if (is3D) {
        editing = false;
        relationPopupArmed = false;
        if (relationPopupTimer)
            hideRelationPopup();
        is3D = false;
        draftSpatial = acceptedSpatial;
        draftSpatialUndo.clear();
        draftSpatialRedo.clear();
        selectedId.clear();
        spatialProposals.clear();
        view->set3D(false);
        view->setSpatialDrawing(sketch::SpatialSketch{});
        spatialActivePlane->setVisible(false);
        if (selectedZ)
            selectedZ->setVisible(false);
        applySpatialProposalBtn->setVisible(false);
        spatialProposalsList->setVisible(false);
        plane->setVisible(true);
        sketches->setVisible(true);
        emit editingChanged();
        return;
    }
    clearDimensionInput();
    clearInference();
    clearLineEdit();
    view->cancelPointerInput();
    pendingArcJoin.reset();
    resumeLineTool.clear();
    lineContinuationAnchor = false;
    draft = accepted;
    selectedId.clear();
    editing = false;
    relationPopupArmed = false;
    if (relationPopupTimer)
        hideRelationPopup();
    draftUndo.clear();
    draftRedo.clear();
    clicks.clear();
    client->discardSketchPreview();
    rebuild();
    emit editingChanged();
}
void SketchPanel::cancelInput() {
    if (!editing || committing)
        return;
    if (smartDimensionActive()) {
        if (dimensionOperands.empty()) {
            clearDimensionInput();
            setTool("Select / drag");
        } else {
            dimensionOperands.clear();
            dimensionAxis.clear();
            dimensionCandidate.reset();
            dimensionStage = DimensionStage::Selecting;
            refreshDimensionInput();
        }
        return;
    }
    dragFeedback.clear();
    clearInference();
    if (gestureBefore) {
        cancelGesture();
        view->cancelPointerInput();
        context->setText("Drag canceled · pregesture draft retained");
        return;
    }
    if (!lineEditBefore.empty()) {
        clearLineEdit();
        context->setText("Line edit preview canceled · draft retained");
        return;
    }
    // Esc in an arc reached from a Line chain drops the arc and returns to that tool.
    auto resumed = resumeLineTool;
    bool pending = view->cancelPointerInput() || !clicks.empty();
    clicks.clear();
    pendingArcJoin.reset();
    leaveLineArc();
    lineContinuationAnchor = false;
    if (!pending && resumed.isEmpty()) {
        tool->setCurrentText("Select / drag");
        selectedId.clear();
    }
    rebuild();
    context->setText(!resumed.isEmpty() ? "Arc canceled · " + resumed + " tool active"
                     : pending          ? "Current input canceled"
                                        : "Select geometry to edit");
}
void SketchPanel::beginLineArc(QString source, int end) {
    if (!editing || (tool->currentText() != "Line" && tool->currentText() != "Polyline"))
        return;
    auto previous = tool->currentText();
    tool->setCurrentText("Tangent Arc");
    resumeLineTool = previous;
    transitionSource = {source, end};
    view->beginTangent(source, end);
}
void SketchPanel::resumeLineChain(QString curve, int end) {
    auto next = resumeLineTool;
    auto &source = current().entity(curve);
    auto finish = sketch::curveEnd(current(), source, end);
    bool arc = source.kind == "Arc";
    tool->setCurrentText(next);
    // A line shares the endpoint entity; an arc end needs the explicit join.
    if (arc)
        pendingArcJoin = std::pair{curve, end};
    clicks = {finish};
    lineContinuationAnchor = true;
    rebuild();
    view->continueFrom(curve, end);
}
void SketchPanel::leaveLineArc() {
    if (resumeLineTool.isEmpty())
        return;
    auto next = resumeLineTool;
    resumeLineTool.clear();
    if (tool->currentText() == "Tangent Arc")
        tool->setCurrentText(next);
}
void SketchPanel::endChain() {
    auto name = tool->currentText();
    if (!editing || committing || (name != "Line" && name != "Polyline"))
        return;
    bool pending = view->cancelPointerInput() || !clicks.empty();
    clicks.clear();
    pendingArcJoin.reset();
    lineContinuationAnchor = false;
    rebuild();
    if (pending)
        context->setText("Chain ended · " + name + " tool active");
}
void SketchPanel::updateToolFields() {
    auto *form = qobject_cast<QFormLayout *>(x->parentWidget()->layout());
    auto t = tool->currentText();
    bool draw = t != "Select / drag" && t != "Trim / extend" && t != "Smart Dimension";
    // A sketch editing operation runs under Select / drag; another tool closes it.
    if (!editing || (t != "Select / drag" && !editOperation.isEmpty())) {
        if (!editOperation.isEmpty())
            clearLineEdit();
        editOperation.clear();
    }
    refreshLineEdit();
    bool arc = t == "Arc" || t == "3 Point Arc" || t == "Tangent Arc";
    rootForm->setRowVisible(splineDegree, t == "Spline");
    rootForm->setRowVisible(splineClosed, t == "Spline");
    rootForm->setRowVisible(finishSpline, t == "Spline");
    view->setCurveInput(t, clicks, splineDegree->value(), splineClosed->isChecked());
    rootForm->setRowVisible(rectangleMethod, t == "Rectangle");
    rootForm->setRowVisible(slotMethod, t == "Slot");
    rootForm->setRowVisible(slotLengthMode,
                            t == "Slot" && !sketch::curvedSlot(slotMethod->currentText()));
    rootForm->setRowVisible(slotAddDimensions, t == "Slot");
    view->setSlotInput(slotMethod->currentText(), clicks);
    if (t == "Rectangle")
        view->setRectangleInput(rectangleMethod->currentText(), clicks);
    qobject_cast<QFormLayout *>(arcMethod->parentWidget()->layout())->setRowVisible(arcMethod, arc);
    {
        QSignalBlocker block(arcMethod);
        arcMethod->setCurrentIndex(t == "Tangent Arc" ? 2 : t == "3 Point Arc" ? 1 : 0);
    }
    for (auto *field : {x, y})
        form->setRowVisible(field, draw && t != "Tangent Arc");
    form->setRowVisible(radius, t == "Circle" || t == "Arc" || t == "3 Point Arc");
    form->setRowVisible(start, (t == "Arc" || t == "3 Point Arc"));
    form->setRowVisible(sweep, (t == "Arc" || t == "3 Point Arc"));
    form->setRowVisible(construction, draw);
    auto *numericToggle = propertyPane->findChild<QToolButton *>("numericSketchInputToggle");
    numericToggle->setVisible(draw);
    x->parentWidget()->setVisible(draw && numericToggle->isChecked());
    form->setRowVisible(add, draw && t != "Tangent Arc");
    updateSelection();
    add->setEnabled(editing && t != "Tangent Arc");
    add->setToolTip(t == "Tangent Arc" ? "Choose a source endpoint in the canvas"
                                       : "Create precise numeric geometry");
    add->setText(t == "Circle" || t == "Arc" || t == "3 Point Arc"
                     ? "Add center with numeric radius"
                     : "Add coordinate / next vertex");
}
void SketchPanel::rebuild() {
    dragFeedback.clear();
    // Dynamic Mirror ends with the edit, or when its mirror line is gone.
    if (!dynamicMirrorLine.isEmpty() &&
        (!editing || draft.empty() ||
         std::none_of(current().entities.begin(), current().entities.end(),
                      [&](auto &e) { return e.id == dynamicMirrorLine; }))) {
        dynamicMirrorLine.clear();
        dynamicMirrorPending.clear();
    }
    view->setDynamicMirrorLine(dynamicMirrorLine);
    syncing = true;
    auto constraintId = constraints->currentItem()
                            ? constraints->currentItem()->data(Qt::UserRole).toString()
                            : QString();
    int at = sketches->currentIndex();
    auto &all = editing ? draft : accepted;
    sketches->clear();
    for (auto &s : all)
        sketches->addItem(s.name, s.id);
    sketches->setCurrentIndex(std::clamp(at, 0, std::max(0, int(all.size()) - 1)));
    entities->clear();
    constraints->clear();
    if (!all.empty()) {
        auto &s = current();
        int number = 0;
        for (auto &e : s.entities) {
            auto *item = new QListWidgetItem(e.kind + " " + QString::number(++number) +
                                                 (e.construction ? " · construction" : ""),
                                             entities);
            item->setToolTip(e.id);
            item->setData(Qt::UserRole, e.id);
            item->setSelected(e.id == selectedId);
        }
        for (auto &c : s.constraints) {
            QString label =
                c.kind == "ArcTangent"  ? "Tangent at endpoints"
                : c.kind == "ArcNormal" ? "Normal at endpoints"
                : c.kind == "ArcCoincident"
                    ? "Coincident endpoint"
                    : c.kind + " · " +
                          (c.expression.isEmpty() ? QString::number(c.value) : c.expression);
            if (!c.driving)
                label = "Reference · " + label;
            auto *item = new QListWidgetItem(label, constraints);
            item->setData(Qt::UserRole, c.id);
            if (c.id == constraintId)
                constraints->setCurrentItem(item);
        }
        view->showSketch(s, selectedId, editing);
    } else
        view->clearSketch();
    refreshExistingRelations();
    view->setInputAnchor(clicks.empty() ? std::nullopt : std::optional(clicks.back()));
    view->setRectangleInput(rectangleMethod->currentText(), clicks);
    view->setSlotInput(slotMethod->currentText(), clicks);
    view->setCurveInput(tool->currentText(), clicks, splineDegree->value(),
                        splineClosed->isChecked());
    refreshPierceSources();
    refreshLineEdit();
    syncing = false;
    updateRelations();
    for (auto *b : {add, addConstraint, setDimension, removeConstraint, setName})
        b->setEnabled(editing && (b != add || tool->currentText() != "Tangent Arc"));
    cancel->setEnabled(editing && !committing);
    updateRelations();
    updateSelection();
    context->setText(editing ? current().name + " · Editing" : "Choose a sketch to edit");
    rootForm->setRowVisible(create, !editing);
    rootForm->setRowVisible(edit, !editing && !accepted.empty());
    rootForm->setRowVisible(plane, !editing);
    rootForm->setRowVisible(sketches, !editing);
    rootForm->setRowVisible(tool, false);
    rootForm->setRowVisible(propertyPane->findChild<QCheckBox *>("sketchGrid"), false);
}
void SketchPanel::addAt(sketch::Vec2 p, bool snapInput) {
    if (is3D) {
        sketch::Vec3 lastAnchor{0, 0, 0};
        if (!currentSpatial().entities.empty()) {
            for (auto it = currentSpatial().entities.rbegin();
                 it != currentSpatial().entities.rend(); ++it) {
                if (it->kind == "Point") {
                    lastAnchor = it->point;
                    break;
                }
            }
        }
        sketch::Vec3 p3;
        if (activeSpatialPlane == "YZ")
            p3 = {lastAnchor[0], p.x, p.y};
        else if (activeSpatialPlane == "ZX")
            p3 = {p.y, lastAnchor[1], p.x};
        else
            p3 = {p.x, p.y, lastAnchor[2]};

        rememberSpatial(currentSpatial());
        bool c = construction->isChecked();
        if (tool->currentText() == "Point") {
            currentSpatial().point(p3, c);
            clicks.clear();
        } else {
            if (clicks.empty()) {
                QString ptId = currentSpatial().point(p3, c);
                clicks.push_back(p);
                selectedId = ptId;
            } else {
                QString prevPtId;
                for (auto it = currentSpatial().entities.rbegin();
                     it != currentSpatial().entities.rend(); ++it) {
                    if (it->kind == "Point") {
                        prevPtId = it->id;
                        break;
                    }
                }
                QString ptId = currentSpatial().point(p3, c);
                QString lineId = currentSpatial().line(prevPtId, ptId, c);
                selectedId = lineId;
                clicks = {p};
            }
        }
        refreshSpatial();
        return;
    }
    auto before = current();
    auto candidate = current();
    auto nextClicks = clicks;
    auto &s = candidate;
    QString newLine;
    bool joinedEndpoint = false, nextIsContinuation = false;
    if (snapInput)
        p = view->snapPoint(p);
    bool c = construction->isChecked();
    QString t = tool->currentText();
    auto point = [&](sketch::Vec2 q) {
        QString id;
        s.snap(q, 1e-10, 0, &id);
        return id.isEmpty() ? s.point(q, c) : id;
    };
    if (t == "Point")
        point(p);
    else if (t == "Circle" || t == "Arc" || t == "3 Point Arc") {
        bool ok;
        double r = radius->text().toDouble(&ok);
        domain::check(ok, "InvalidInput", "Numeric radius required");
        r = domain::toSI(r, "length", property("units").toString());
        domain::check(r > 1e-9, "InvalidGeometry", "Positive radius required");
        if (t == "Circle")
            s.circle(point(p), r, c);
        else {
            bool a, b;
            double startAngle = start->text().toDouble(&a), sweepAngle = sweep->text().toDouble(&b);
            domain::check(a && b, "InvalidInput", "Numeric arc angles required");
            s.arc(point(p), r, domain::toSI(startAngle, "angle", "deg"),
                  domain::toSI(sweepAngle, "angle", "deg"), c);
        }
    } else if (t == "Perimeter Circle") {
        // CM-263: three clicks on the periphery. A click on a line, circle or arc makes the
        // circle tangent to it; a click on a point puts the point on the circle.
        if (nextClicks.empty())
            perimeterPicks.clear();
        nextClicks.push_back(p);
        // Only a canvas click carries the entity under the pointer.
        auto hit = snapInput ? view->pressedEntity() : QString();
        bool known = std::any_of(s.entities.begin(), s.entities.end(),
                                 [&](const auto &e) { return e.id == hit; });
        perimeterPicks.append(known ? hit : QString());
        if (nextClicks.size() == 3) {
            sketch::createPerimeterCircle(
                s, {nextClicks[0], nextClicks[1], nextClicks[2]},
                {perimeterPicks.value(0), perimeterPicks.value(1), perimeterPicks.value(2)}, c);
            nextClicks.clear();
            perimeterPicks.clear();
        }
    } else if (sketch::advancedCurve(t)) {
        domain::check(nextClicks.size() < 63, "ResourceLimit", "At most 63 input control points");
        nextClicks.push_back(p);
        if (t != "Spline" && int(nextClicks.size()) == sketch::curveInputCount(t)) {
            sketch::createCurveInput(s, t, nextClicks, splineDegree->value(),
                                     splineClosed->isChecked(), c);
            nextClicks.clear();
        }
    } else if (t == "Slot") {
        nextClicks.push_back(p);
        if (int(nextClicks.size()) == sketch::slotInputCount(slotMethod->currentText())) {
            sketch::createSlot(s, slotMethod->currentText(), nextClicks,
                               slotLengthMode->currentText(), slotAddDimensions->isChecked(), c);
            nextClicks.clear();
        }
    } else if (t == "Rectangle") {
        nextClicks.push_back(p);
        if (int(nextClicks.size()) == sketch::rectangleInputCount(rectangleMethod->currentText())) {
            sketch::createRectangle(s, rectangleMethod->currentText(), nextClicks, c);
            nextClicks.clear();
        }
    } else {
        nextClicks.push_back(p);
        if (nextClicks.size() >= 2) {
            auto a = nextClicks[nextClicks.size() - 2];
            domain::check(sketch::length(a, p) > 1e-9, "InvalidGeometry",
                          "Distinct vertices required");
            {
                auto first = point(a);
                newLine = s.line(first, point(p), c);
                if (pendingArcJoin) {
                    // The arc may already be joined to this point: it ended on it.
                    bool joined = std::any_of(s.constraints.begin(), s.constraints.end(),
                                              [&](const sketch::Constraint &c) {
                                                  return c.kind == "ArcCoincident" &&
                                                         c.a == pendingArcJoin->first &&
                                                         c.b == first &&
                                                         int(c.value) == pendingArcJoin->second;
                                              });
                    if (!joined) {
                        sketch::Constraint join;
                        join.kind = "ArcCoincident";
                        join.a = pendingArcJoin->first;
                        join.b = first;
                        join.value = pendingArcJoin->second;
                        join.second = 0;
                        s.constraints.push_back(join);
                    }
                    joinedEndpoint = true;
                }
            }
            if (t == "Line" && snapInput) {
                nextClicks = {p};
                nextIsContinuation = true;
            } else if (t != "Polyline")
                nextClicks.clear();
        }
    }
    candidate.validate();
    current() = std::move(candidate);
    clicks = std::move(nextClicks);
    remember(std::move(before));
    if (joinedEndpoint)
        pendingArcJoin.reset();
    lineContinuationAnchor = nextIsContinuation;
    rebuild();
    if (!newLine.isEmpty())
        view->continueFrom(newLine, 1);
}
void SketchPanel::finishSplineInput() {
    domain::check(editing && tool->currentText() == "Spline", "InvalidInput",
                  "Choose the Spline tool");
    auto before = current(), candidate = before;
    auto id = sketch::createSpline(candidate, clicks, splineDegree->value(),
                                   splineClosed->isChecked(), construction->isChecked());
    current() = std::move(candidate);
    clicks.clear();
    selectedId = id;
    remember(std::move(before));
    rebuild();
}
void SketchPanel::previewDraft() {
    if (is3D) {
        guard([&] {
            auto model = model::editSupportedSpatialSketches(supportDocument,
                                                             sketch::encodeSpatial(draftSpatial));
            supportPreviewPending = true;
            client->projectCommand("PreviewModelSupports", fields({{"model", model.map()}}));
        });
        return;
    }
    clearInference();
    if (view->sizingCircle() || view->sizingArc()) {
        context->setText("Finish or cancel the circle/arc before solving");
        return;
    }
    if (!clicks.empty() && tool->currentText() != "Polyline" && !lineContinuationAnchor) {
        context->setText("Complete the remaining vertices before previewing");
        return;
    }
    guard([&] {
        if (supportDocument.contains(QStringLiteral("model_supports"))) {
            supportPreviewPending = true;
            client->projectCommand("PreviewModelSupports",
                                   fields({{"model", model::editSupportedSketches(
                                                         supportDocument, sketch::encode(draft))
                                                         .map()}}));
        } else
            client->projectCommand("PreviewSketches",
                                   fields({{"sketches", sketch::encode(draft)}}));
    });
}
// A Convert Entities sketch is editable: drawn geometry, relations and dimensions may join
// the converted members, which stay read-only.
bool SketchPanel::selectionEditable() const {
    return true;
}
bool SketchPanel::convertedMember(QString id) const {
    return model::convertedMembers(supportDocument, sketchId()).contains(id);
}
bool SketchPanel::dimensionAvailable() const {
    return editing && selectionEditable() && client->ready() && !client->outstanding() &&
           !dimensionEditing && lineEditBefore.empty();
}

void SketchPanel::chooseSketch(QString id) {
    if (!editing)
        sketches->setCurrentIndex(sketches->findData(id));
}
void SketchPanel::choosePlane(QString name) {
    if (!editing)
        plane->setCurrentText(name);
}
bool SketchPanel::convertEntities(const QList<Selection> &picks) {
    if (!editing || is3D || committing || client->outstanding())
        return false;
    if (picks.empty()) {
        context->setText("Pick model edges, vertices or faces in the graphics area first "
                         "(Ctrl/Cmd-click adds), then Convert Entities");
        return false;
    }
    bool converted = false;
    guard([&] {
        auto id = current().id;
        // The draft goes with the conversion, as for Repair supports: the accepted revision
        // ends this edit, and editing resumes on the same sketch with the converted members.
        auto model = model::editSupportedSketches(supportDocument, sketch::encode(draft));
        SupportEditor dialog(client, supportDocument, this, {}, model, picks);
        dialog.convertInto(id);
        resumeEditing = id;
        converted = dialog.exec() == QDialog::Accepted;
        if (!converted)
            resumeEditing.clear();
        else
            resumeEdit();
    });
    return converted;
}
// Waits for the accepted revision to end the committed edit and for the worker to be idle;
// Client::changed calls it again until then.
void SketchPanel::resumeEdit() {
    if (resumeEditing.isEmpty() || editing || !client->ready() || client->outstanding() ||
        committing)
        return;
    auto id = std::exchange(resumeEditing, QString());
    chooseSketch(id);
    if (sketches->currentData().toString() == id)
        editSelected();
}
void SketchPanel::editSelected(QString entity) {
    if (!client->ready() || client->outstanding() || committing)
        return;
    if (!editing) {
        if (accepted.empty())
            return;
        draft = accepted;
        editing = true;
        draftUndo.clear();
        draftRedo.clear();
    }
    clicks.clear();
    tool->setCurrentText("Select / drag");
    if (!entity.isEmpty())
        selectedId = entity;
    rebuild();
    emit editingChanged();
}
void SketchPanel::setTool(QString name) {
    tool->setCurrentText(name);
    view->setFocus();
}
void SketchPanel::remember(sketch::Sketch before) {
    if (before.map() == current().map())
        return;
    queueInference(before);
    // Dynamic Mirror while drawing: the lines, circles and arcs a drawing tool just made are
    // mirrored next, after the automatic relations.
    auto drawingTool = !QStringList{"Select / drag", "Trim / extend", "Smart Dimension"}.contains(
        tool->currentText());
    if (!dynamicMirrorLine.isEmpty() && !dynamicMirrorApplying && drawingTool) {
        QSet<QString> old;
        for (auto &e : before.entities)
            old.insert(e.id);
        for (auto &e : current().entities)
            if (!old.contains(e.id) && (e.kind == "Line" || e.kind == "Circle" || e.kind == "Arc"))
                dynamicMirrorPending.append(e.id);
        if (!dynamicMirrorPending.isEmpty()) {
            dynamicMirrorWait = 0;
            QTimer::singleShot(0, this, [this] { sendDynamicMirror(); });
        }
    }
    clearLineEdit();
    if (draftUndo.size() >= 40)
        draftUndo.erase(draftUndo.begin());
    draftUndo.push_back(std::move(before));
    draftRedo.clear();
    emit editingChanged();
}
void SketchPanel::undoDraftEdit() {
    if (!editing || client->outstanding() || committing)
        return;
    if (is3D) {
        if (draftSpatialUndo.empty())
            return;
        draftSpatialRedo.push_back(currentSpatial());
        currentSpatial() = draftSpatialUndo.back();
        draftSpatialUndo.pop_back();
        refreshSpatial();
        emit editingChanged();
        return;
    }
    if (draftUndo.empty())
        return;
    clearInference();
    clearLineEdit();
    view->cancelPointerInput();
    pendingArcJoin.reset();
    lineContinuationAnchor = false;
    leaveLineArc();
    clicks.clear();
    draftRedo.push_back(current());
    current() = std::move(draftUndo.back());
    draftUndo.pop_back();
    selectedId.clear();
    relationSelectionOrder.clear();
    rebuild();
    client->discardSketchPreview();
    emit editingChanged();
}
void SketchPanel::redoDraftEdit() {
    if (!editing || client->outstanding() || committing)
        return;
    if (is3D) {
        if (draftSpatialRedo.empty())
            return;
        draftSpatialUndo.push_back(currentSpatial());
        currentSpatial() = draftSpatialRedo.back();
        draftSpatialRedo.pop_back();
        refreshSpatial();
        emit editingChanged();
        return;
    }
    if (draftRedo.empty())
        return;
    clearInference();
    clearLineEdit();
    view->cancelPointerInput();
    pendingArcJoin.reset();
    lineContinuationAnchor = false;
    leaveLineArc();
    clicks.clear();
    draftUndo.push_back(current());
    current() = std::move(draftRedo.back());
    draftRedo.pop_back();
    selectedId.clear();
    relationSelectionOrder.clear();
    rebuild();
    client->discardSketchPreview();
    emit editingChanged();
}
void SketchPanel::selectEntity(QString id) {
    if (togglePreviewedInstance(id))
        return;
    selectedId = id;
    relationSelectionOrder = id.isEmpty() ? QStringList{} : QStringList{id};
    QSignalBlocker block(entities);
    for (int i = 0; i < entities->count(); ++i)
        entities->item(i)->setSelected(entities->item(i)->data(Qt::UserRole).toString() == id);
    view->setSelectedIds(relationSelectionOrder);
    if (is3D) {
        view->setSpatialDrawing(currentSpatial());
        updateRelations();
        updateSelection();
        emit selectionChanged();
        return;
    }
    if (!(editing ? draft : accepted).empty())
        view->showSketch(current(), selectedId, editing);
    updateRelations();
    updateSelection();
    if (!editOperation.isEmpty() && lineEditBefore.empty())
        takeEditSelection();
    emit selectionChanged();
}
void SketchPanel::toggleEntity(QString id) {
    // The entity list keeps the selection; its change handler appends a newly selected id
    // to relationSelectionOrder, so canvas picks keep their click order, as list picks do.
    for (int i = 0; i < entities->count(); ++i)
        if (entities->item(i)->data(Qt::UserRole).toString() == id) {
            entities->item(i)->setSelected(!entities->item(i)->isSelected());
            return;
        }
}
void SketchPanel::updateSelection() {
    if (is3D) {
        bool selected = !draftSpatial.empty() && !selectedId.isEmpty();
        if (selectionGroup->isHidden() == selected)
            selectionGroup->setVisible(selected);
        if (!selected)
            return;
        try {
            const auto &e = currentSpatial().entity(selectedId);
            selectionTitle->setText(e.kind + " (" + e.id + ")");
            double u = domain::toSI(1, "length", property("units").toString());
            if (e.kind == "Point") {
                selectedX->setVisible(true);
                selectedX->setText(preciseNumber(e.point[0] / u));
                selectedY->setVisible(true);
                selectedY->setText(preciseNumber(e.point[1] / u));
                if (selectedZ) {
                    selectedZ->setVisible(true);
                    selectedZ->setText(preciseNumber(e.point[2] / u));
                }
            } else {
                selectedX->setVisible(false);
                selectedY->setVisible(false);
                if (selectedZ)
                    selectedZ->setVisible(false);
            }
            selectedRadius->setVisible(false);
            selectedWidth->setVisible(false);
            selectedHeight->setVisible(false);
            selectedStart->setVisible(false);
            selectedSweep->setVisible(false);
            selectedRotation->setVisible(false);
            selectedSideAngle->setVisible(false);
            applySelection->setEnabled(editing && e.kind == "Point");
            removeEntity->setEnabled(editing);
        } catch (...) {
            selectedId.clear();
            selectionGroup->setVisible(false);
        }
        return;
    }
    bool selected = !(editing ? draft : accepted).empty() && !selectedId.isEmpty();
    if (selected) {
        bool exists = false;
        for (auto &e : current().entities)
            if (e.id == selectedId)
                exists = true;
        if (!exists) {
            selectedId.clear();
            selected = false;
        }
    }
    if (selectionGroup->isHidden() == selected)
        selectionGroup->setVisible(selected);
    if (!selected)
        return;
    auto &s = current();
    auto &e = s.entity(selectedId);
    auto rect = sketch::rectangleOf(s, selectedId);
    auto group = sketch::constructionOf(s, selectedId);
    bool slot = group && group->kind == "Slot";
    bool exact = sketch::advancedCurve(e.kind),
         conic = sketch::ellipseCurve(e.kind) || e.kind == "Parabola", spline = e.kind == "Spline";
    bool round = !group && (e.kind == "Circle" || e.kind == "Arc");
    auto *form = qobject_cast<QFormLayout *>(selectionGroup->layout());
    if (auto label = qobject_cast<QLabel *>(form->labelForField(selectedHeight)))
        label->setText(sketch::ellipseCurve(e.kind)                ? "Minor radius"
                       : slot                                      ? "Slot width"
                       : group && group->method == "Parallelogram" ? "Side length"
                                                                   : "Height");
    if (auto label = qobject_cast<QLabel *>(form->labelForField(selectedWidth)))
        label->setText(exact  ? (e.kind == "Parabola" ? "Focal distance" : "Major radius")
                       : slot ? (sketch::curvedSlot(group->method) ? "Path radius"
                                                                   : group->lengthMode + " length")
                       : group && group->method == "Parallelogram" ? "Base length"
                                                                   : "Width");
    auto rowVisible = [&](QWidget *field, bool on) {
        if (field->isHidden() == on)
            form->setRowVisible(field, on);
    };
    rowVisible(selectedRadius, round);
    rowVisible(selectedWidth, bool(rect) || slot || conic);
    rowVisible(selectedHeight, bool(rect) || slot || sketch::ellipseCurve(e.kind));
    rowVisible(selectedRotation,
               conic || (group && group->method != "Corner" && group->method != "Center"));
    rowVisible(selectedSideAngle, group && group->method == "Parallelogram");
    rowVisible(selectedStart, exact ? e.kind != "Ellipse" : !group && e.kind == "Arc");
    rowVisible(selectedSweep, exact  ? e.kind != "Ellipse"
                              : slot ? sketch::curvedSlot(group->method)
                                     : !group && e.kind == "Arc");
    for (QWidget *field : std::array<QWidget *, 5>{selectedControls, selectedWeights, selectedKnots,
                                                   selectedMultiplicities, selectedCurveDegree})
        rowVisible(field, spline);
    if (auto label = qobject_cast<QLabel *>(form->labelForField(selectedStart)))
        label->setText(e.kind == "Parabola" ? "First extent (display units)"
                       : spline             ? "Start parameter"
                                            : "Start (degrees)");
    if (auto label = qobject_cast<QLabel *>(form->labelForField(selectedSweep)))
        label->setText(e.kind == "Parabola" ? "Extent span (display units)"
                       : spline             ? "Parameter span"
                                            : "Sweep (degrees)");
    auto p = e.kind == "Point" ? e.point : s.entity(e.a).point;
    double width = 0, height = 0;
    if (conic) {
        p = s.entity(e.a).point;
        auto focus = s.entity(e.b).point;
        double f = sketch::length(p, focus);
        width = e.kind == "Parabola" ? f : std::hypot(f, e.radius);
        height = e.radius;
        selectedRotation->setText(QString::number(
            std::atan2(focus.y - p.y, focus.x - p.x) * 180 / sketch::arcPi, 'g', 17));
    } else if (slot) {
        auto parameters = sketch::slotParameters(s, *group);
        p = parameters.anchor;
        width = sketch::curvedSlot(group->method)
                    ? parameters.radius
                    : parameters.length +
                          (group->lengthMode == "Overall Length" ? parameters.width : 0);
        height = parameters.width;
        selectedRotation->setText(
            QString::number(parameters.rotation * 180 / sketch::arcPi, 'g', 15));
    } else if (group) {
        auto parameters = sketch::rectangleParameters(s, *group);
        p = parameters.anchor;
        width = parameters.width;
        height = parameters.side;
        selectedRotation->setText(
            QString::number(parameters.rotation * 180 / 3.141592653589793, 'g', 12));
        selectedSideAngle->setText(
            QString::number(parameters.sideAngle * 180 / 3.141592653589793, 'g', 12));
    } else if (rect) {
        double maxX = -1e100, maxY = -1e100;
        p = {1e100, 1e100};
        for (auto &id : rect->points) {
            auto q = s.entity(id).point;
            p.x = std::min(p.x, q.x);
            p.y = std::min(p.y, q.y);
            maxX = std::max(maxX, q.x);
            maxY = std::max(maxY, q.y);
        }
        width = maxX - p.x;
        height = maxY - p.y;
    }
    QString units = property("units").toString();
    if (units.isEmpty())
        units = "mm";
    double unit = domain::toSI(1, "length", units);
    auto text = [&](double value) {
        double displayed = value / unit;
        return preciseNumber(std::abs(displayed) < 1e-10 ? 0 : displayed);
    };
    auto dim = [&](QString id, double value) {
        for (auto &c : s.constraints)
            if (c.driving && (c.kind == "Radius" || c.kind == "Length") && c.a == id)
                return c.expression.isEmpty() ? text(c.value) : c.expression;
        return text(value);
    };
    selectedX->setText(text(p.x));
    selectedY->setText(text(p.y));
    selectedRadius->setText(dim(e.id, e.radius));
    selectedStart->setText(QString::number(e.start * 180 / 3.141592653589793, 'g', 12));
    selectedSweep->setText(QString::number(
        (slot ? sketch::slotParameters(s, *group).sweep : e.sweep) * 180 / 3.141592653589793, 'g',
        12));
    selectedWidth->setText(text(width));
    selectedHeight->setText(text(height));
    if (e.kind == "Parabola") {
        selectedStart->setText(text(e.start));
        selectedSweep->setText(text(e.sweep));
    }
    if (spline) {
        selectedStart->setText(preciseNumber(e.start));
        selectedSweep->setText(preciseNumber(e.sweep));
        auto numbers = [](const auto &values) {
            QStringList out;
            for (auto v : values)
                out.append(preciseNumber(v));
            return out.join(" ");
        };
        selectedWeights->setText(numbers(e.weights));
        selectedKnots->setText(numbers(e.knots));
        QStringList mult;
        for (auto v : e.multiplicities)
            mult.append(QString::number(v));
        selectedMultiplicities->setText(mult.join(" "));
        selectedCurveDegree->setValue(e.degree);
        QStringList controls;
        for (auto id : e.poles) {
            auto p = s.entity(id).point;
            controls.append(preciseNumber(p.x / unit) + " " + preciseNumber(p.y / unit));
        }
        selectedControls->setPlainText(controls.join("\n"));
    }
    if (group && !slot) {
        for (int i = 0; i < 2; ++i) {
            QString id = group->edges[i];
            for (auto &c : s.constraints)
                if (c.driving && c.kind == "Length" && (c.a == id || c.a == group->edges[i + 2]))
                    id = c.a;
            (i == 0 ? selectedWidth : selectedHeight)->setText(dim(id, i == 0 ? width : height));
        }
    } else if (slot) {
        for (auto &c : s.constraints)
            if (!c.expression.isEmpty()) {
                if (c.kind == "Diameter" && c.a == group->edges[2])
                    selectedHeight->setText(c.expression);
                if (c.a == group->diagonals[0] &&
                    QStringList{"Length", "SlotLength", "Radius"}.contains(c.kind))
                    selectedWidth->setText(c.expression);
                if (c.kind == "Sweep" && c.a == group->diagonals[0])
                    selectedSweep->setText(c.expression);
            }
    } else if (rect)
        for (auto &id : rect->lines) {
            auto &line = s.entity(id);
            auto a = s.entity(line.a).point, b = s.entity(line.b).point;
            for (auto &c : s.constraints)
                if (c.kind == "Length" && c.a == id) {
                    if (std::abs(a.y - b.y) < 1e-10)
                        selectedWidth->setText(dim(id, width));
                    else
                        selectedHeight->setText(dim(id, height));
                }
        }
    selectionTitle->setText((group  ? group->method + " " + group->kind
                             : rect ? "Rectangle"
                                    : e.kind) +
                            " · " + units);
    bool idle = !client->outstanding();
    applySelection->setEnabled(editing && idle);
    removeEntity->setEnabled(editing && idle);
    removeEntity->setText(slot ? "Delete slot" : rect ? "Delete rectangle" : "Delete selection");
    for (auto *field : {selectedX, selectedY, selectedWidth, selectedHeight, selectedRadius,
                        selectedStart, selectedSweep, selectedRotation, selectedSideAngle,
                        selectedWeights, selectedKnots, selectedMultiplicities})
        field->setReadOnly(!editing || !idle);
    selectedControls->setReadOnly(!editing || !idle);
    for (auto *field : {selectedX, selectedY, selectedRadius, selectedWidth, selectedHeight,
                        selectedRotation, selectedSideAngle, selectedStart, selectedSweep,
                        selectedWeights, selectedKnots, selectedMultiplicities})
        if (!field->hasFocus())
            field->setCursorPosition(0);
    selectedCurveDegree->setEnabled(editing && idle);
}
void SketchPanel::applySelected() {
    if (is3D) {
        if (!editing || selectedId.isEmpty())
            return;
        try {
            auto &e = currentSpatial().entity(selectedId);
            if (e.kind == "Point") {
                double u = domain::toSI(1, "length", property("units").toString());
                bool okX = false, okY = false, okZ = false;
                double nx = selectedX->text().toDouble(&okX) * u;
                double ny = selectedY->text().toDouble(&okY) * u;
                double nz = selectedZ ? selectedZ->text().toDouble(&okZ) * u : 0.0;
                if (okX && okY && (!selectedZ || okZ)) {
                    rememberSpatial(currentSpatial());
                    e.point = {nx, ny, nz};
                    refreshSpatial();
                }
            }
        } catch (...) {
        }
        return;
    }
    domain::check(editing && !selectedId.isEmpty(), "InvalidInput",
                  "Edit a sketch and select geometry");
    auto before = current(), candidate = before;
    auto &e = candidate.entity(selectedId);
    auto rect = sketch::rectangleOf(before, selectedId);
    auto group = sketch::constructionOf(before, selectedId);
    QString units = property("units").toString();
    auto number = [&](QLineEdit *field) {
        bool ok;
        double value = field->text().toDouble(&ok);
        domain::check(ok, "InvalidInput", "Numeric position required");
        return domain::toSI(value, "length", units);
    };
    double x = number(selectedX), y = number(selectedY);
    auto dimension = [&](QString id, QString kind, QLineEdit *field, double old) {
        bool numeric;
        double n = field->text().toDouble(&numeric);
        if (numeric)
            n = domain::toSI(n, "length", units);
        if (numeric)
            domain::check(n > 1e-9, "InvalidGeometry", "Positive size required");
        QString expression = field->text() + (numeric ? " " + units : QString());
        for (auto &c : candidate.constraints)
            if (c.driving && c.kind == kind && c.a == id) {
                c.expression = expression;
                return numeric ? n : old;
            }
        if (!numeric || group) {
            sketch::Constraint c;
            c.kind = kind;
            c.a = id;
            c.expression = expression;
            candidate.constraints.push_back(c);
        }
        return numeric ? n : old;
    };
    if (sketch::advancedCurve(e.kind)) {
        auto scalar = [](QLineEdit *field) {
            bool ok;
            double n = field->text().toDouble(&ok);
            domain::check(ok && std::isfinite(n), "InvalidInput",
                          "Finite numeric curve parameter required");
            return n;
        };
        if (e.kind == "Spline") {
            domain::check(selectedControls->toPlainText().toUtf8().size() <= 8192, "ResourceLimit",
                          "Control geometry text is too large");
            auto rows = selectedControls->toPlainText().split('\n', Qt::SkipEmptyParts);
            domain::check(rows.size() == e.poles.size(), "InvalidInput",
                          "Keep the identified control-point count when editing coordinates");
            auto old = before.entity(e.a).point;
            QMap<QString, sketch::Vec2> points;
            for (int i = 0; i < rows.size(); ++i) {
                auto coordinates =
                    rows[i].split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts);
                domain::check(coordinates.size() == 2, "InvalidInput",
                              "Two coordinates per control-point row required");
                bool ax, ay;
                double px = coordinates[0].toDouble(&ax), py = coordinates[1].toDouble(&ay);
                domain::check(ax && ay, "InvalidInput",
                              "Numeric control-point coordinates required");
                sketch::Vec2 q{domain::toSI(px, "length", units) + x - old.x,
                               domain::toSI(py, "length", units) + y - old.y};
                if (points.contains(e.poles[i]))
                    domain::check(sketch::length(points[e.poles[i]], q) < 1e-12, "InvalidInput",
                                  "Closed spline endpoint rows must agree");
                points[e.poles[i]] = q;
            }
            for (auto i = points.begin(); i != points.end(); ++i)
                candidate.entity(i.key()).point = i.value();
            auto numbers = [](QLineEdit *field) {
                auto list = field->text().split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts);
                domain::check(list.size() <= 64, "ResourceLimit", "At most 64 spline coefficients");
                std::vector<double> out;
                for (auto text : list) {
                    bool ok;
                    double n = text.toDouble(&ok);
                    domain::check(ok && std::isfinite(n), "InvalidInput",
                                  "Finite numeric spline coefficients required");
                    out.push_back(n);
                }
                return out;
            };
            e.weights = numbers(selectedWeights);
            e.knots = numbers(selectedKnots);
            e.multiplicities.clear();
            for (double n : numbers(selectedMultiplicities)) {
                domain::check(n >= 1 && n <= 6 && std::floor(n) == n, "InvalidInput",
                              "Integer knot multiplicities from 1 to 6 required");
                e.multiplicities.push_back(int(n));
            }
            e.degree = selectedCurveDegree->value();
            e.start = scalar(selectedStart);
            e.sweep = scalar(selectedSweep);
        } else {
            double major = number(selectedWidth),
                   minor = sketch::ellipseCurve(e.kind) ? number(selectedHeight) : 0,
                   rotation = scalar(selectedRotation) * sketch::arcPi / 180;
            domain::check(major > 1e-9 && (!sketch::ellipseCurve(e.kind) ||
                                           (minor > 1e-9 && major > minor + 1e-9)),
                          "InvalidGeometry", "Positive distinct curve dimensions required");
            double f = e.kind == "Parabola" ? major : std::sqrt(major * major - minor * minor);
            candidate.entity(e.a).point = {x, y};
            candidate.entity(e.b).point = {x + f * std::cos(rotation), y + f * std::sin(rotation)};
            if (sketch::ellipseCurve(e.kind))
                e.radius = minor;
            if (e.kind == "Parabola") {
                e.start = number(selectedStart);
                e.sweep = number(selectedSweep);
            } else if (e.kind == "EllipticalArc") {
                e.start = scalar(selectedStart) * sketch::arcPi / 180;
                e.sweep = scalar(selectedSweep) * sketch::arcPi / 180;
            }
        }
    } else if (group && group->kind == "Slot") {
        auto parameters = sketch::slotParameters(before, *group);
        parameters.anchor = {x, y};
        auto read = [&](QLineEdit *field, double old) {
            bool ok;
            double value = field->text().toDouble(&ok);
            return ok ? domain::toSI(value, "length", units) : old;
        };
        parameters.width = read(selectedHeight, parameters.width);
        if (sketch::curvedSlot(group->method))
            parameters.radius = read(selectedWidth, parameters.radius);
        else
            parameters.length =
                read(selectedWidth,
                     parameters.length +
                         (group->lengthMode == "Overall Length" ? parameters.width : 0)) -
                (group->lengthMode == "Overall Length" ? parameters.width : 0);
        bool ok;
        parameters.rotation = selectedRotation->text().toDouble(&ok) * sketch::arcPi / 180;
        domain::check(ok, "InvalidInput", "Numeric slot rotation required");
        if (sketch::curvedSlot(group->method)) {
            double sweep = selectedSweep->text().toDouble(&ok);
            if (ok)
                parameters.sweep = sweep * sketch::arcPi / 180;
        }
        for (auto &constraint : before.constraints)
            if (constraint.driving && !group->relations.contains(constraint.id)) {
                auto members = sketch::constructionMembers(*group);
                bool ownDimension =
                    (constraint.a == group->edges[2] && constraint.kind == "Diameter") ||
                    (constraint.a == group->diagonals[0] &&
                     QStringList{"Length", "SlotLength", "Radius", "Sweep"}.contains(
                         constraint.kind));
                domain::check(
                    ownDimension ||
                        (!members.contains(constraint.a) && !members.contains(constraint.b)),
                    "ConstrainedGeometry",
                    "Slot has another controlling relation; edit or remove it explicitly");
            }
        sketch::resizeSlot(candidate, *group, parameters);
        sketch::slotDimensions(candidate, *group);
        for (auto &constraint : candidate.constraints) {
            QLineEdit *field = nullptr;
            if (constraint.kind == "Diameter" && constraint.a == group->edges[2])
                field = selectedHeight;
            else if (constraint.a == group->diagonals[0] &&
                     QStringList{"Length", "SlotLength", "Radius"}.contains(constraint.kind))
                field = selectedWidth;
            else if (constraint.kind == "Sweep" && constraint.a == group->diagonals[0])
                field = selectedSweep;
            if (field && constraint.driving) {
                bool numeric;
                field->text().toDouble(&numeric);
                constraint.expression =
                    field->text() +
                    (numeric ? (constraint.kind == "Sweep" ? " deg" : " " + units) : QString());
            }
        }
        for (auto &g : candidate.groups)
            if (g.id == group->id)
                g.dimensions = true;
    } else if (group) {
        auto parameters = sketch::rectangleParameters(before, *group);
        auto driving = [&](int side) {
            QString id = group->edges[side];
            for (auto &c : before.constraints)
                if (c.driving && c.kind == "Length" && (c.a == id || c.a == group->edges[side + 2]))
                    id = c.a;
            return id;
        };
        parameters.anchor = {x, y};
        parameters.width = dimension(driving(0), "Length", selectedWidth, parameters.width);
        parameters.side = dimension(driving(1), "Length", selectedHeight, parameters.side);
        auto angle = [&](QLineEdit *field) {
            bool ok;
            double v = field->text().toDouble(&ok);
            domain::check(ok, "InvalidInput", "Numeric rectangle angle required");
            return domain::toSI(v, "angle", "deg");
        };
        if (group->method != "Corner" && group->method != "Center")
            parameters.rotation = angle(selectedRotation);
        if (group->method == "Parallelogram")
            parameters.sideAngle = angle(selectedSideAngle);
        sketch::resizeRectangle(candidate, *group, parameters);
        sketch::checkConstructionEdit(before, candidate, *group);
    } else if (rect) {
        double left = 1e100, right = -1e100, bottom = 1e100, top = -1e100;
        QString horizontal, vertical;
        for (auto &id : rect->points) {
            auto p = before.entity(id).point;
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            bottom = std::min(bottom, p.y);
            top = std::max(top, p.y);
        }
        for (auto &id : rect->lines) {
            auto &l = before.entity(id);
            auto a = before.entity(l.a).point, b = before.entity(l.b).point;
            if (std::abs(a.y - b.y) < 1e-10)
                horizontal = id;
            else
                vertical = id;
        }
        // Prefer an existing driving dimension, on either parallel edge.
        for (auto &c : before.constraints)
            if (c.driving && c.kind == "Length")
                for (auto &id : rect->lines)
                    if (c.a == id) {
                        auto &l = before.entity(id);
                        if (std::abs(before.entity(l.a).point.y - before.entity(l.b).point.y) <
                            1e-10)
                            horizontal = id;
                        else
                            vertical = id;
                    }
        double w = dimension(horizontal, "Length", selectedWidth, right - left),
               h = dimension(vertical, "Length", selectedHeight, top - bottom);
        for (auto &id : rect->points) {
            auto p = before.entity(id).point;
            candidate.entity(id).point = {x + (p.x - left) / (right - left) * w,
                                          y + (p.y - bottom) / (top - bottom) * h};
        }
    } else if (e.kind == "Circle" || e.kind == "Arc") {
        candidate.entity(e.a).point = {x, y};
        e.radius = dimension(e.id, "Radius", selectedRadius, e.radius);
        if (e.kind == "Arc") {
            bool a, b;
            double start = selectedStart->text().toDouble(&a),
                   sweep = selectedSweep->text().toDouble(&b);
            domain::check(a && b, "InvalidInput", "Numeric arc angles required");
            e.start = domain::toSI(start, "angle", "deg");
            e.sweep = domain::toSI(sweep, "angle", "deg");
        }
    } else if (e.kind == "Point")
        e.point = {x, y};
    else {
        auto p = before.entity(e.a).point;
        candidate = sketch::dragEntity(before, e.id, p, {x, y});
    }
    // Fixed point anchors remain explicit: changing a size must not silently move them.
    for (auto &c : candidate.constraints)
        if (c.kind == "Fixed") {
            auto p = candidate.entity(c.a).point;
            domain::check(std::abs(p.x - c.value) < 1e-10 && std::abs(p.y - c.second) < 1e-10,
                          "ConstrainedGeometry",
                          "A fixed point would move. Remove or edit its Fixed relation first.");
        }
    candidate.validate();
    current() = std::move(candidate);
    remember(std::move(before));
    rebuild();
    previewDraft();
}
void SketchPanel::deleteSelected() {
    if (!editing || selectedId.isEmpty())
        return;
    if (is3D) {
        rememberSpatial(currentSpatial());
        auto &ents = currentSpatial().entities;
        ents.erase(std::remove_if(ents.begin(), ents.end(),
                                  [&](const auto &e) {
                                      return e.id == selectedId || e.a == selectedId ||
                                             e.b == selectedId;
                                  }),
                   ents.end());
        auto &cons = currentSpatial().constraints;
        cons.erase(std::remove_if(cons.begin(), cons.end(),
                                  [&](const auto &c) {
                                      return c.a == selectedId || c.b == selectedId ||
                                             c.third == selectedId;
                                  }),
                   cons.end());
        selectedId.clear();
        refreshSpatial();
        return;
    }
    if (convertedMember(selectedId)) {
        context->setText(convertedReadOnly);
        return;
    }
    view->cancelPointerInput();
    auto before = current();
    current() = sketch::eraseEntity(before, selectedId);
    selectedId.clear();
    relationSelectionOrder.clear();
    remember(std::move(before));
    rebuild();
}
void SketchPanel::refreshPierceSources() {
    auto selected = pierceSource->currentData().toMap();
    QString oldSketch = selected.value("sketch").toString(),
            oldEntity = selected.value("entity").toString();
    QSignalBlocker blocker(pierceSource);
    pierceSource->clear();
    if (!editing || draft.empty())
        return;
    int chosen = -1;
    for (auto &s : draft) {
        if (s.id == current().id)
            continue;
        int number = 0;
        for (auto &e : s.entities) {
            ++number;
            auto range =
                e.kind == "Point" ? std::pair<double, double>{-1, 1} : sketch::curveRange(e);
            sketch::CurveReference ref{"Self",
                                       s.id,
                                       e.id,
                                       e.kind,
                                       range.first,
                                       range.second,
                                       (range.first + range.second) / 2};
            pierceSource->addItem(s.name + " · " + e.kind + " " + QString::number(number),
                                  ref.map().toVariantMap());
            if (s.id == oldSketch && e.id == oldEntity)
                chosen = pierceSource->count() - 1;
        }
    }
    pierceSource->setCurrentIndex(chosen >= 0 ? chosen : 0);
    if (chosen < 0 && pierceSource->count()) {
        auto source = pierceSource->currentData().toMap();
        pierceLower->setText(QString::number(source.value("lower").toDouble(), 'g', 17));
        pierceUpper->setText(QString::number(source.value("upper").toDouble(), 'g', 17));
    }
}
sketch::CurveReference SketchPanel::pierceReference() const {
    auto source = QCborMap::fromVariantMap(pierceSource->currentData().toMap());
    domain::check(!source.isEmpty(), "ReferenceMissing", "Select a source in another sketch");
    auto ref = sketch::CurveReference::parse(source);
    bool a, b;
    ref.lower = pierceLower->text().toDouble(&a);
    ref.upper = pierceUpper->text().toDouble(&b);
    domain::check(a && b, "InvalidInput", "Numeric source parameter interval required");
    ref.parameter = (ref.lower + ref.upper) / 2;
    ref.validate();
    return ref;
}
void SketchPanel::updateRelations() {
    if (is3D) {
        relation->clear();
        if (relationSelectionOrder.size() == 1) {
            try {
                auto k = currentSpatial().entity(relationSelectionOrder[0]).kind;
                if (k == "Line")
                    relation->addItems(
                        {"AlongX", "AlongY", "AlongZ", "ParallelYZ", "ParallelZX", "Fixed"});
                else if (k == "Point")
                    relation->addItems({"Fixed"});
            } catch (...) {
            }
        } else if (relationSelectionOrder.size() == 2) {
            try {
                auto k1 = currentSpatial().entity(relationSelectionOrder[0]).kind;
                auto k2 = currentSpatial().entity(relationSelectionOrder[1]).kind;
                if (k1 == "Line" && k2 == "Line")
                    relation->addItems({"Parallel", "Perpendicular", "EqualLength", "Angle"});
                else if (k1 == "Point" && k2 == "Point")
                    relation->addItems({"Coincident", "Distance"});
                else
                    relation->addItems({"Coincident", "Distance"});
            } catch (...) {
            }
        } else if (relationSelectionOrder.size() > 2) {
            relation->addItems({"EqualLength"});
        }
        addConstraint->setEnabled(!relationSelectionOrder.isEmpty() && relation->count() > 0);
        return;
    }
    if (!editing || draft.empty())
        return;
    auto kind = relation->currentData().toString();
    if (kind.isEmpty())
        kind = relation->currentText();
    auto form = qobject_cast<QFormLayout *>(contactParameterA->parentWidget()->layout());
    form->setRowVisible(contactParameterA, kind == "CurveTangent");
    form->setRowVisible(contactParameterB, kind == "CurveTangent");
    for (QWidget *field : std::initializer_list<QWidget *>{pierceSource, pierceLower, pierceUpper,
                                                           pierceBranch, repairPierce})
        form->setRowVisible(field, kind == "Pierce");
    repairPierce->setEnabled(!client->outstanding());
    auto ids = relationIds();
    auto *model = qobject_cast<QStandardItemModel *>(relation->model());
    for (int i = 0; i < relation->count(); ++i) {
        auto kind = relation->itemData(i).toString();
        if (kind.isEmpty())
            kind = relation->itemText(i);
        auto reason = relationReason(kind, ids);
        auto row = model->item(i);
        row->setEnabled(reason.isEmpty());
        row->setToolTip(reason);
    }
    addConstraint->setEnabled(!client->outstanding() &&
                              model->item(relation->currentIndex())->isEnabled());
}
void SketchPanel::addRelation() {
    if (is3D) {
        if (relation->count() > 0)
            addSpatialRelation(relation->currentText());
        return;
    }
    domain::check(editing, "InvalidInput", "Begin a sketch edit first");
    auto ids = relationIds();
    domain::check(!ids.empty() && ids.size() <= 256, "InvalidInput",
                  "Select geometry for the relation");
    auto kind = relation->currentData().toString();
    if (kind.isEmpty())
        kind = relation->currentText();
    applyRelation(kind, ids);
}
QString SketchPanel::entityLabel(const QString &id) {
    auto &s = current();
    for (size_t i = 0; i < s.entities.size(); ++i)
        if (s.entities[i].id == id)
            return s.entities[i].kind + " " + QString::number(i + 1);
    return id.right(8);
}
QString SketchPanel::relationStatus(const sketch::Constraint &c) const {
    if (conflictingRelations.contains(c.id))
        return "Conflicting";
    if (redundantRelations.contains(c.id))
        return "Redundant";
    return "Satisfied";
}
QString SketchPanel::relationLabel(const sketch::Constraint &c) {
    QStringList operands;
    for (auto id : {c.a, c.b, c.third})
        if (!id.isEmpty())
            operands << entityLabel(id);
    return c.kind + " · " + operands.join(", ") + " · " + relationStatus(c);
}
// The relations of the selected entities (the Existing Relations rollout).
void SketchPanel::refreshExistingRelations() {
    if (!existingRelations)
        return;
    QSignalBlocker blocker(existingRelations);
    existingRelations->clear();
    if (!editing || draft.empty() || is3D) {
        deleteExisting->setEnabled(false);
        deleteAllExisting->setEnabled(false);
        return;
    }
    QSet<QString> selected;
    for (auto *item : entities->selectedItems())
        selected.insert(item->data(Qt::UserRole).toString());
    for (auto &c : current().constraints) {
        if (sketch::dimensional(c.kind) ||
            !(selected.contains(c.a) || selected.contains(c.b) || selected.contains(c.third)))
            continue;
        auto *item = new QListWidgetItem(relationLabel(c), existingRelations);
        item->setData(Qt::UserRole, c.id);
    }
    deleteExisting->setEnabled(existingRelations->count() > 0);
    deleteAllExisting->setEnabled(existingRelations->count() > 0);
}
// Deletes relations as one draft edit. A relation that keeps a rectangle construction, or
// one generated by Convert Entities, is refused and nothing is deleted.
void SketchPanel::deleteRelations(const QStringList &ids) {
    domain::check(editing && !is3D, "InvalidInput", "Begin a sketch edit first");
    auto before = current(), candidate = before;
    auto generated = model::convertedMembers(supportDocument, sketchId());
    for (auto &id : ids) {
        auto it = std::find_if(candidate.constraints.begin(), candidate.constraints.end(),
                               [&](auto &c) { return c.id == id; });
        domain::check(it != candidate.constraints.end(), "InvalidInput",
                      "Selection changed; select the relation again");
        domain::check(!model::generatedConstraint(*it, generated), "UnsupportedOperation",
                      convertedReadOnly);
        for (auto &g : candidate.groups)
            domain::check(!g.relations.contains(id), "ConstructionRelation",
                          "This relation preserves a rectangle construction. Edit or "
                          "delete the construction instead.");
    }
    std::erase_if(candidate.constraints, [&](auto &c) { return ids.contains(c.id); });
    candidate.validate();
    current() = std::move(candidate);
    remember(std::move(before));
    rebuild();
}
// Display/Delete Relations (T4 p. 36): every relation of the sketch, or those of the
// selection, with their entities and status. Deletions apply on OK as one draft edit.
void SketchPanel::displayRelations() {
    guard([&] {
        domain::check(editing && !is3D && !draft.empty(), "InvalidInput",
                      "Begin a sketch edit first");
        QDialog dialog(this);
        dialog.setObjectName("displayRelationsDialog");
        dialog.setWindowTitle("Display/Delete Relations");
        auto *layout = new QVBoxLayout(&dialog);
        auto *filter = new QComboBox;
        filter->setObjectName("displayRelationsFilter");
        filter->addItems({"All in this sketch", "Selected entities"});
        if (!entities->selectedItems().empty())
            filter->setCurrentIndex(1);
        layout->addWidget(filter);
        auto *table = new QTreeWidget;
        table->setObjectName("displayRelationsList");
        table->setHeaderLabels({"Relation", "Entities", "Status"});
        table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        layout->addWidget(table);
        auto *buttonsRow = new QHBoxLayout;
        auto *remove = new QPushButton("Delete");
        remove->setObjectName("displayRelationsDelete");
        auto *removeAll = new QPushButton("Delete All");
        removeAll->setObjectName("displayRelationsDeleteAll");
        buttonsRow->addWidget(remove);
        buttonsRow->addWidget(removeAll);
        layout->addLayout(buttonsRow);
        auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout->addWidget(box);
        connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QSet<QString> deleted, selected;
        for (auto *item : entities->selectedItems())
            selected.insert(item->data(Qt::UserRole).toString());
        auto fill = [&] {
            table->clear();
            for (auto &c : current().constraints) {
                if (sketch::dimensional(c.kind) || deleted.contains(c.id))
                    continue;
                if (filter->currentIndex() == 1 &&
                    !(selected.contains(c.a) || selected.contains(c.b) ||
                      selected.contains(c.third)))
                    continue;
                QStringList operands;
                for (auto id : {c.a, c.b, c.third})
                    if (!id.isEmpty())
                        operands << entityLabel(id);
                auto *row = new QTreeWidgetItem(
                    table, QStringList{c.kind, operands.join(", "), relationStatus(c)});
                row->setData(0, Qt::UserRole, c.id);
            }
        };
        fill();
        connect(filter, &QComboBox::currentIndexChanged, &dialog, [&] { fill(); });
        connect(remove, &QPushButton::clicked, &dialog, [&] {
            for (auto *row : table->selectedItems())
                deleted.insert(row->data(0, Qt::UserRole).toString());
            fill();
        });
        connect(removeAll, &QPushButton::clicked, &dialog, [&] {
            for (int i = 0; i < table->topLevelItemCount(); ++i)
                deleted.insert(table->topLevelItem(i)->data(0, Qt::UserRole).toString());
            fill();
        });
        if (dialog.exec() == QDialog::Accepted && !deleted.empty())
            deleteRelations(QStringList(deleted.begin(), deleted.end()));
    });
}
// The selection in click order, then any other selected rows in list order.
QStringList SketchPanel::relationIds() const {
    auto selected = entities->selectedItems();
    QStringList ids;
    for (auto id : relationSelectionOrder)
        for (auto *item : selected)
            if (item->data(Qt::UserRole).toString() == id)
                ids.append(id);
    for (auto *item : selected) {
        auto id = item->data(Qt::UserRole).toString();
        if (!ids.contains(id))
            ids.append(id);
    }
    return ids;
}
// Why `kind` cannot relate `ids`, or empty when it can. The PropertyManager's relation list
// and the pop-up relation toolbar both use it.
QString SketchPanel::relationReason(QString kind, const QStringList &ids) const {
    const auto &drawn = const_cast<SketchPanel *>(this)->current();
    if (ids.empty())
        return "Select geometry for the relation";
    for (auto id : ids)
        if (std::none_of(drawn.entities.begin(), drawn.entities.end(),
                         [&](auto &entity) { return entity.id == id; }))
            return "Selection changed; select geometry again";
    // As in SOLIDWORKS, a relation needs at least one entity that can move: converted
    // members (projected edges, vertices, planes and axes) are read-only.
    if (std::all_of(ids.begin(), ids.end(), [&](auto &id) { return convertedMember(id); }))
        return "Converted members cannot move; select drawn geometry too";
    // A projected edge, plane or axis acts as a line (T4 p13), but cannot turn: it may join
    // a Horizontal or Vertical relation only when it already lies that way.
    if (kind == "Horizontal" || kind == "Vertical")
        for (const auto &id : ids) {
            const auto &e = drawn.entity(id);
            if (!convertedMember(id) || e.kind != "Line")
                continue;
            auto a = drawn.entity(e.a).point, b = drawn.entity(e.b).point;
            double off = kind == "Horizontal" ? b.y - a.y : b.x - a.x;
            if (std::abs(off) > 1e-9 * std::max(1e-3, sketch::length(a, b)))
                return "A converted line that is not " + kind.toLower() + " cannot move";
        }
    QString reason;
    if (batchSelection(drawn, kind, ids)) {
        try {
            relationBatch(drawn, kind, ids);
        } catch (const domain::Error &e) {
            reason = e.what();
        }
    } else {
        QString a = ids.value(0), b = ids.value(1), third = ids.value(2);
        relationOperands(drawn, kind, a, b, third);
        reason = ids.size() > 3 ? QString("This relation uses at most three entities")
                                : sketch::constraintReason(drawn, kind, a, b, third);
        if (ids.size() == 3 && kind != "Intersection" && kind != "Symmetric")
            reason = "This relation uses at most two entities";
    }
    if (reason.isEmpty() && kind == "Pierce" && pierceSource->count() == 0)
        reason = "Create source geometry in another sketch first";
    return reason;
}
void SketchPanel::applyRelation(QString kind, QStringList ids) {
    domain::check(editing, "InvalidInput", "Begin a sketch edit first");
    auto reason = relationReason(kind, ids);
    domain::check(reason.isEmpty(), "UnsupportedOperation", reason);
    sketch::Constraint c;
    c.kind = kind;
    if (batchSelection(current(), c.kind, ids)) {
        auto candidate = current();
        auto batch = relationBatch(candidate, c.kind, ids);
        candidate.constraints.insert(candidate.constraints.end(), batch.begin(), batch.end());
        candidate.validate();
        auto before = current();
        current() = std::move(candidate);
        remember(std::move(before));
        rebuild();
        return;
    }
    c.a = ids.value(0);
    c.b = ids.value(1);
    c.third = ids.value(2);
    relationOperands(current(), c.kind, c.a, c.b, c.third);
    if (c.kind == "Pierce")
        c.reference = pierceReference();
    if (c.kind == "CurveTangent") {
        bool first, second;
        c.value = contactParameterA->text().toDouble(&first);
        c.second = contactParameterB->text().toDouble(&second);
        domain::check(first && second, "InvalidInput", "Numeric curve contact parameters required");
        auto u = sketch::curveDerivative(current(), current().entity(c.a), c.value),
             v = sketch::curveDerivative(current(), current().entity(c.b), c.second);
        c.reversed = u.x * v.x + u.y * v.y < 0;
    }
    if (c.kind == "Fixed") {
        auto position = sketch::location(current(), current().entity(c.a));
        c.value = position.x;
        c.second = position.y;
    }
    if (c.kind == "Tangent" && current().entity(c.a).kind != "Line") {
        auto &a = current().entity(c.a), &b = current().entity(c.b);
        c.value = sketch::length(current().entity(a.a).point, current().entity(b.a).point) <
                          std::max(a.radius, b.radius)
                      ? 1
                      : 0;
    }
    if (c.kind == "Coincident" && current().entity(c.b).kind == "Spline") {
        auto &curve = current().entity(c.b);
        auto range = sketch::curveRange(curve);
        double best = 1e100;
        for (int i = 0; i <= 128; ++i) {
            double t = range.first + (range.second - range.first) * i / 128;
            double distance = sketch::length(current().entity(c.a).point,
                                             sketch::curveValue(current(), curve, t));
            if (distance < best) {
                best = distance;
                c.second = t;
            }
        }
    }
    if (QStringList{"Length", "Distance", "Angle", "Radius"}.contains(c.kind)) {
        c.expression = value->text();
        // The label shows the value from the start, not 0 until the worker's solve. A value
        // that does not evaluate is left for the worker to refuse with its reason.
        try {
            auto q = expression::Environment(current().names).evaluate(c.expression);
            if (q.dimension ==
                (sketch::angularDimension(c.kind) ? expression::angle : expression::length))
                c.value = q.value;
        } catch (const std::exception &) {
        }
    }
    auto before = current();
    current().constraints.push_back(c);
    remember(std::move(before));
    rebuild();
}
QString SketchPanel::popupLabel(const QString &kind) {
    if (kind == "Merge")
        return "Merge Points";
    if (kind == "Fixed")
        return "Fix";
    return "Make " + kind;
}
QStringList SketchPanel::popupRelations() const {
    // Relations that need no value or extra input, in the order of the PropertyManager list.
    // Each one passes the same relationReason check that enables a row of that list.
    static const QStringList kinds{"Horizontal",    "Vertical",   "Collinear", "Parallel",
                                   "Perpendicular", "Tangent",    "Equal",     "Coincident",
                                   "Midpoint",      "Concentric", "Coradial",  "Symmetric",
                                   "Intersection",  "Merge",      "Fixed"};
    QStringList offered;
    if (!editing || is3D)
        return offered;
    auto ids = relationIds();
    if (ids.isEmpty())
        return offered;
    for (const auto &kind : kinds)
        if (relationReason(kind, ids).isEmpty())
            offered << kind;
    return offered;
}
bool SketchPanel::relationPopupVisible() const {
    return relationPopup && relationPopup->isVisible();
}
void SketchPanel::armRelationPopup() {
    hideRelationPopup();
    relationPopupArmed = editing && !is3D && tool->currentText() == "Select / drag" &&
                         lineEditBefore.empty() && !relationIds().isEmpty();
    if (relationPopupArmed)
        relationPopupTimer->start();
}
void SketchPanel::hideRelationPopup() {
    relationPopupTimer->stop();
    if (relationPopup)
        relationPopup->hide();
}
void SketchPanel::showRelationPopup() {
    if (!relationPopupArmed)
        return;
    auto kinds = popupRelations();
    if (kinds.isEmpty())
        return;
    if (!relationPopup) {
        relationPopup = new QFrame(view);
        relationPopup->setObjectName("sketchRelationPopup");
        relationPopup->setFrameShape(QFrame::StyledPanel);
        relationPopup->setAutoFillBackground(true);
        auto *row = new QHBoxLayout(relationPopup);
        row->setContentsMargins(3, 3, 3, 3);
        row->setSpacing(2);
    }
    auto *row = relationPopup->layout();
    while (auto *item = row->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const auto &kind : kinds) {
        auto *button = new QToolButton(relationPopup);
        button->setObjectName("relationPopup" + kind);
        button->setText(popupLabel(kind));
        button->setToolTip(popupLabel(kind));
        row->addWidget(button);
        connect(button, &QToolButton::clicked, this, [this, kind] {
            auto ids = relationIds();
            relationPopupArmed = false;
            hideRelationPopup();
            guard([&] { applyRelation(kind, ids); });
        });
    }
    relationPopup->adjustSize();
    // Below and right of the pointer, kept inside the canvas.
    auto at = relationPopupAnchor + QPoint(16, 16);
    at.setX(std::clamp(at.x(), 0, std::max(0, view->width() - relationPopup->width())));
    at.setY(std::clamp(at.y(), 0, std::max(0, view->height() - relationPopup->height())));
    relationPopup->move(at);
    relationPopup->show();
    relationPopup->raise();
}
bool SketchPanel::eventFilter(QObject *watched, QEvent *event) {
    if (watched == view && relationPopupTimer) {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
            // A new pick re-arms the toolbar through the selection signals.
            hideRelationPopup();
            relationPopupAnchor = static_cast<QMouseEvent *>(event)->position().toPoint();
            break;
        case QEvent::MouseMove: {
            auto *e = static_cast<QMouseEvent *>(event);
            auto at = e->position().toPoint();
            if (e->buttons() != Qt::NoButton) {
                hideRelationPopup(); // A drag: wait for the release.
            } else if (relationPopupVisible()) {
                // The toolbar disappears once the pointer moves away from it.
                if ((at - relationPopupAnchor).manhattanLength() > 96) {
                    relationPopupArmed = false;
                    hideRelationPopup();
                }
            } else if (relationPopupArmed) {
                // It appears only when the mouse rests: each move restarts the wait.
                relationPopupAnchor = at;
                relationPopupTimer->start();
            }
            break;
        }
        case QEvent::MouseButtonRelease:
            if (relationPopupArmed && !relationPopupVisible())
                relationPopupTimer->start();
            break;
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}
} // namespace cad
