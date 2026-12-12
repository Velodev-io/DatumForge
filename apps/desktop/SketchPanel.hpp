#pragma once
#include "protocol/Client.hpp"
#include "render/SketchView.hpp"
#include "sketch/Editing.hpp"
#include "sketch/SpatialSketch.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
class QFrame;
class QTimer;
namespace cad {
class SketchPanel : public QWidget {
    Q_OBJECT
    Client *client;
    QCborMap supportDocument;
    bool supportPreviewPending = false;
    QWidget *propertyPane;
    QFormLayout *rootForm;
    SketchView *view;
    QComboBox *sketches, *plane, *tool, *relation;
    QComboBox *arcMethod;
    QComboBox *rectangleMethod;
    QComboBox *slotMethod, *slotLengthMode;
    QCheckBox *slotAddDimensions;
    QSpinBox *splineDegree, *selectedCurveDegree;
    QCheckBox *splineClosed;
    QPushButton *finishSpline;
    QLineEdit *selectedWeights, *selectedKnots, *selectedMultiplicities;
    QLineEdit *contactParameterA, *contactParameterB;
    QComboBox *pierceSource, *pierceBranch;
    QLineEdit *pierceLower, *pierceUpper;
    QPushButton *repairPierce;
    void refreshPierceSources();
    sketch::CurveReference pierceReference() const;
    QPlainTextEdit *selectedControls;
    QLineEdit *x, *y, *radius, *start, *sweep, *value, *nameExpression;
    QCheckBox *construction;
    QListWidget *entities, *constraints;
    QLabel *context, *selectionTitle;
    QGroupBox *selectionGroup;
    QLineEdit *selectedX, *selectedY, *selectedZ = nullptr, *selectedRadius, *selectedWidth,
                                      *selectedHeight, *selectedStart, *selectedSweep;
    QLineEdit *selectedRotation, *selectedSideAngle;
    QPushButton *applySelection, *removeEntity;
    bool is3D = false;
    QString activeSpatialPlane = "XY";
    std::vector<sketch::SpatialSketch> acceptedSpatial, draftSpatial;
    std::vector<sketch::SpatialSketch> draftSpatialUndo, draftSpatialRedo;
    std::vector<sketch::SpatialConstraint> spatialProposals;
    QComboBox *spatialActivePlane = nullptr;
    QPushButton *applySpatialProposalBtn = nullptr;
    QListWidget *spatialProposalsList = nullptr;
    sketch::SpatialSketch &currentSpatial();
    const sketch::SpatialSketch &currentSpatial() const;
    void rememberSpatial(const sketch::SpatialSketch &before);
    void refreshSpatial();
    void proposeSpatialRelations();
    QGroupBox *lineEditGroup;
    QComboBox *lineEditMode, *lineEditSource;
    QListWidget *lineEditBoundaries, *lineEditDisclosure;
    QLineEdit *lineEditX, *lineEditY;
    QCheckBox *lineEditConsent;
    QPushButton *lineEditPreview, *lineEditApply, *lineEditCancel;
    QCborArray lineEditBefore, lineEditCandidate;
    void clearLineEdit();
    // Previews the PropertyManager's edit, or `edit` when one is given (a canvas gesture).
    void requestLineEdit(QCborMap edit = {});
    // Power trim, click and move: the line end clicked, moved by the next click.
    QString powerMoveLine, powerMoveEnd;
    // Dynamic Mirror while drawing (T3 Tutorial 2, T5 pp. 6-7): the mirror line, the drawn
    // curves not mirrored yet, and whether the outstanding preview is theirs.
    QString dynamicMirrorLine;
    QStringList dynamicMirrorPending;
    bool dynamicMirrorRequest = false, dynamicMirrorApplying = false;
    int dynamicMirrorWait = 0;
    void sendDynamicMirror();
    void refreshLineEdit();
    // Sketch editing operations beyond Trim / extend (CM2): the family whose PropertyManager
    // is open ("Fillet", "Offset", "Mirror", "Pattern", "Move"), or empty.
    QString editOperation;
    QLabel *lineEditHelp = nullptr;
    QComboBox *editMethod = nullptr, *editCaps = nullptr, *editMirrorLine = nullptr;
    QMap<QString, QLineEdit *> editNumbers;
    QMap<QString, QCheckBox *> editChecks;
    QLineEdit *editPick2X = nullptr, *editPick2Y = nullptr;
    bool cornerFirstPick = false;
    // CM2-B Instances to Skip: the skipped pattern instance indices (0 is the seed; a linear
    // index is i * count2 + j), listed in `editSkip` and toggled by clicking a previewed
    // instance on the canvas. `patternRecord` is the edit record an Edit Sketch Pattern
    // reopens, or empty for a new pattern.
    QListWidget *editSkip = nullptr;
    QSet<int> patternSkip;
    QString patternRecord;
    int patternTotal() const;
    void refreshSkipList();
    bool togglePreviewedInstance(const QString &id);
    void layoutSketchEdit();
    void takeEditSelection();
    QCborMap sketchEditRequest() const;
    std::optional<sketch::Sketch> gestureBefore;
    QCborArray gestureAllBefore, gesturePreview;
    bool gestureIsWorker = false, gestureFinishing = false;
    void finishGesture();
    void cancelGesture();
    sketch::Vec2 gestureOrigin;
    QString gestureError, dragFeedback;
    std::vector<sketch::Sketch> draftUndo, draftRedo;
    QPushButton *preview, *accept, *cancel, *edit, *create, *add, *addConstraint, *removeConstraint,
        *setDimension, *setName;
    std::vector<sketch::Sketch> accepted, draft;
    QString document, selectedId, workerEpoch;
    // The sketch to edit again after Convert Entities committed its draft.
    QString resumeEditing;
    QStringList relationSelectionOrder;
    QString resumeLineTool;
    // Curve end the transitioned arc started from; valid while resumeLineTool is set.
    std::pair<QString, int> transitionSource;
    void beginLineArc(QString source, int end);
    void resumeLineChain(QString curve, int end);
    void leaveLineArc();
    std::optional<std::pair<QString, int>> pendingArcJoin;
    bool lineContinuationAnchor = false;
    qint64 revision = -1;
    bool editing = false, syncing = false, committing = false;
    bool dimensionEditing = false;
    enum class DimensionStage { Off, Selecting, Placing, EditingValue };
    DimensionStage dimensionStage = DimensionStage::Off;
    QString dimensionMode, dimensionAxis;
    QStringList dimensionOperands;
    std::optional<sketch::Constraint> dimensionCandidate;
    void clearDimensionInput();
    void refreshDimensionInput();
    void pickDimension(QString id, sketch::Vec2 at);
    QCheckBox *automaticRelations;
    QPushButton *reviewInference;
    QCborArray inferenceBefore, inferenceReceived, inferenceProposed;
    QStringList inferenceSelection;
    bool inferencePending = false;
    quint64 inferenceGeneration = 0;
    void clearInference();
    void queueInference(const sketch::Sketch &before);
    void completeInference(const QCborArray &diagnostics);
    void reviewProposals(QString kind);
    bool openDimensionEditor(QString constraint = {}, QStringList path = {},
                             std::optional<sketch::Constraint> candidate = {});
    std::vector<sketch::Vec2> clicks;
    QStringList perimeterPicks; // Entity under each Perimeter Circle click.
    sketch::Sketch &current();
    void rebuild();
    void resumeEdit();
    void addAt(sketch::Vec2 p, bool snapInput = false);
    void previewDraft();
    void finishSplineInput();
    void guard(std::function<void()> fn);
    void addRelation();
    QStringList relationIds() const;
    QListWidget *existingRelations = nullptr;
    QPushButton *deleteExisting = nullptr, *deleteAllExisting = nullptr;
    QSet<QString> conflictingRelations, redundantRelations;
    QString entityLabel(const QString &id);
    QString relationStatus(const sketch::Constraint &c) const;
    QString relationLabel(const sketch::Constraint &c);
    void refreshExistingRelations();
    // CM-262: the pop-up relation toolbar, shown near the pointer after a canvas selection
    // once the mouse rests, and hidden when the pointer moves away.
    QFrame *relationPopup = nullptr;
    QTimer *relationPopupTimer = nullptr;
    QPoint relationPopupAnchor;
    bool relationPopupArmed = false;
    void armRelationPopup();
    void showRelationPopup();
    void hideRelationPopup();
    void updateRelations();
    void cancelInput();
    void updateToolFields();
    void updateSelection();
    void selectEntity(QString id);
    // Adds an entity picked with Ctrl/Cmd or Shift to the selection, or removes it.
    void toggleEntity(QString id);
    void applySelected();
    void deleteSelected();
    void remember(sketch::Sketch before);

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

  public:
    explicit SketchPanel(Client *client, QWidget *parent = nullptr);
    // The line Dynamic Mirror mirrors newly drawn curves about, or empty when it is off.
    QString dynamicMirrorAxis() const {
        return dynamicMirrorLine;
    }
    void install(QCborMap document, bool idle);
    bool active() const {
        return editing;
    }
    void begin();
    void begin3D(QString editId = {});
    bool is3DSketch() const {
        return is3D;
    }
    void switchActivePlane();
    void setActiveSpatialPlane(const QString &plane);
    void applySpatialProposal(int index = -1);
    void addSpatialRelation(QString kind);
    // Validation and application shared by the relation list and the pop-up toolbar.
    QString relationReason(QString kind, const QStringList &ids) const;
    void applyRelation(QString kind, QStringList ids);
    // Deletes relations as one undoable draft edit (Existing Relations, Display/Delete).
    void deleteRelations(const QStringList &ids);
    void displayRelations();
    // Relation kinds the pop-up toolbar offers for the selection, in list order; each one
    // passed relationReason, the check the PropertyManager list uses.
    QStringList popupRelations() const;
    static QString popupLabel(const QString &kind);
    bool relationPopupVisible() const;
    void addSpatialDimension(double val, bool driving = true);
    void dragSpatialEntity(QString id, sketch::Vec3 target);
    void discard();
    // Opens the PropertyManager of a sketch editing operation family on the current draft and
    // fills its entities from the canvas selection, in click order.
    void beginEditOperation(const QString &family, const QString &mode = {});
    QString editOperationFamily() const {
        return editOperation;
    }
    static QStringList editOperationModes(const QString &family);
    // Edit Sketch Pattern: reopens the pattern the selected entity belongs to (a seed or an
    // instance) with its stored parameters and skipped instances.
    void beginEditPattern();
    bool patternEditAvailable() const;
    QString patternRecordFor(const QString &entity) const;
    QString editedPattern() const {
        return patternRecord;
    }
    QList<int> skippedInstances() const;
    void editSelected(QString entity = {});
    bool selectionEditable() const;
    // A member Convert Entities generated in the current sketch; it cannot be moved or
    // deleted, only related to.
    bool convertedMember(QString id) const;
    static constexpr const char *convertedReadOnly =
        "Converted members are read-only; edit their source or conversion definition";
    void setTool(QString name);
    // Stops a Line/Polyline chain and keeps the tool active.
    void endChain();
    void undoDraftEdit();
    void redoDraftEdit();
    double unit() const {
        return domain::toSI(1, "length", property("units").toString());
    }
    bool canUndoDraft() const {
        return is3D ? !draftSpatialUndo.empty() : !draftUndo.empty();
    }
    bool canRedoDraft() const {
        return is3D ? !draftSpatialRedo.empty() : !draftRedo.empty();
    }
    SketchView *canvas() const {
        return view;
    }
    QWidget *propertyManager() const {
        return propertyPane;
    }
    bool dimensionAvailable() const;
    bool ordinateAvailable() const;
    bool pathAvailable() const;
    bool proposalAvailable() const;
    QString selectedEntity() const {
        return selectedId;
    }
    QString sketchId() const {
        return sketches->currentData().toString();
    }
    QString sketchName() const {
        return sketches->currentText();
    }
    void chooseSketch(QString id);
    // Convert Entities while sketching: the picked model edges, vertices and faces become
    // members of the edited sketch (SupportEditor, then editing resumes). True if applied.
    bool convertEntities(const QList<Selection> &picks);
    void choosePlane(QString name);
    void dimensionSelection();
    void startSmartDimension(QString mode = {});
    bool smartDimensionActive() const {
        return dimensionStage != DimensionStage::Off;
    }
    void ordinateSelection();
    void pathSelection();
    void inferSelection();
    void fullyDefineSelection();
    void removeSelection() {
        guard([&] { deleteSelected(); });
    }
    void finish() {
        accept->click();
    }
    QString toolName() const {
        return tool->currentText();
    }
  signals:
    void editingChanged();
    void convertEntitiesRequested();
    void toolChanged(QString tool);
    void selectionChanged();
};
} // namespace cad
