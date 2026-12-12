#pragma once
#include "features/Model.hpp"
#include "features/ModelingIntent.hpp"
#include "model/DerivedCurve.hpp"
#include "protocol/Client.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QWidget>
namespace cad {
class FeaturePanel : public QWidget {
    Q_OBJECT
    Client *client;
    QCborMap document, result;
    features::Feature draft;
    QCborArray candidate;
    bool editing = false, validPreview = false, installing = false, commitPending = false;
    bool supportPreviewPending = false, previewAfterInputs = false;

    bool isModeling = false;
    QCborMap modelingDraft;
    // Generated SolidWorks default name; follows the operation until the user renames it.
    QString autoName;
    QCborArray candidateIntents;
    QCborArray currentRegions, repairIntents, inputSketches, inputGeometry;
    QCborMap repairResolution;
    QComboBox *repairPath = nullptr;
    QPushButton *selectRegions = nullptr, *selectDraftFaces = nullptr;
    void chooseRegions();
    void installModelingInputs(QCborMap input);

    QFormLayout *form;
    QWidget *inputs, *evaluation;
    QLineEdit *name;
    QComboBox *profile, *operation, *target, *source, *extent, *distribution;
    QDoubleSpinBox *size, *depth, *angle, *spacing, *density;
    QSpinBox *count;
    QCheckBox *through;
    std::array<QDoubleSpinBox *, 3> origin, axis;
    QLabel *title, *diagnostic, *measurement;
    QPushButton *accept, *previewButton, *cancelButton;
    // SP-D: SolidWorks updates the preview as inputs change; debounced to one request.
    QTimer *autoPreview = nullptr;
    bool autoPreviewOn = true;
    // SolidWorks PropertyManager group boxes (From, Direction 1, ...): a header row that
    // collapses the rows below it. `wanted` holds the rows the current command shows.
    struct Group {
        QString title;
        QToolButton *header = nullptr;
        QList<QWidget *> members, wanted;
        bool collapsed = false;
    };
    QList<Group> groups;
    void buildGroups();
    void applyGroups();
    void setGroupCollapsed(Group &group, bool collapsed);
    void showUnits();

    // CM5 Controls
    QComboBox *handleParameter = nullptr;
    QDoubleSpinBox *handleField = nullptr;
    bool angularHandle = false;
    QComboBox *profileMode = nullptr;
    QCheckBox *flipSide = nullptr;
    QComboBox *startMode = nullptr;
    QDoubleSpinBox *startOffset = nullptr;
    QComboBox *startReference = nullptr;
    QCheckBox *reverseDirection = nullptr;
    QDoubleSpinBox *surfaceOffset = nullptr, *surfaceOffset2 = nullptr;
    QCheckBox *offsetReverse = nullptr, *offsetReverse2 = nullptr;
    QComboBox *dir1Reference = nullptr;
    QCheckBox *draftEnable = nullptr;
    QDoubleSpinBox *draftAngle = nullptr;
    QCheckBox *draftOutward = nullptr;
    QCheckBox *direction2Enable = nullptr;
    QComboBox *extent2 = nullptr;
    QDoubleSpinBox *depth2 = nullptr;
    QComboBox *dir2Reference = nullptr;
    QCheckBox *draft2Enable = nullptr;
    QDoubleSpinBox *draft2Angle = nullptr;
    QCheckBox *draft2Outward = nullptr;
    QComboBox *thinMode = nullptr;
    QDoubleSpinBox *thickness1 = nullptr;
    QDoubleSpinBox *thickness2 = nullptr;
    QCheckBox *thinReverse = nullptr;
    QComboBox *revolveAxis = nullptr;
    QComboBox *revolveExtent = nullptr;
    QDoubleSpinBox *angle2 = nullptr;

    // Standalone Draft controls
    QComboBox *draftNeutral = nullptr;
    QComboBox *draftPull = nullptr;
    QComboBox *draftFaces = nullptr;
    QDoubleSpinBox *draftStandaloneAngle = nullptr;
    QCheckBox *draftStandaloneOutward = nullptr;

    // CM6 Controls
    // Hole Wizard
    QComboBox *holeFamily = nullptr;
    QComboBox *holePlacementFace = nullptr;
    QListWidget *holePoints = nullptr;
    QComboBox *holeDepthReference = nullptr, *holeEndReference = nullptr;
    QDoubleSpinBox *holeTapDiameter = nullptr, *holeTaperAngle = nullptr;
    QDoubleSpinBox *holeThreadPitch = nullptr, *holeThreadDepth = nullptr;
    QLineEdit *holeThreadDesignation = nullptr;
    QLineEdit *holeCatalogSearch = nullptr;
    QComboBox *holeDataset = nullptr;
    QComboBox *holeStandard = nullptr;
    QComboBox *holeType = nullptr;
    QComboBox *holeSize = nullptr;
    QComboBox *holeFit = nullptr;
    QLabel *holeProvenance = nullptr;
    QLabel *holeCatalogMatches = nullptr;
    QCheckBox *holeCustomSizing = nullptr;
    QLabel *holeCatalog = nullptr;
    bool holeCatalogModified = false;
    QDoubleSpinBox *holeDiameter = nullptr;
    QDoubleSpinBox *holeDepth = nullptr;
    QDoubleSpinBox *holeCounterboreDia = nullptr;
    QDoubleSpinBox *holeCounterboreDepth = nullptr;
    QDoubleSpinBox *holeCountersinkDia = nullptr;
    QDoubleSpinBox *holeCountersinkAngle = nullptr;
    QDoubleSpinBox *holeDrillAngle = nullptr;
    QComboBox *holeTermination = nullptr;

    // Treatments: Fillet & Chamfer
    QComboBox *filletMethod = nullptr;
    QDoubleSpinBox *filletRadius = nullptr;
    QCheckBox *filletPropagateTangent = nullptr;
    QListWidget *filletEdges = nullptr;
    QComboBox *filletVariableEdge = nullptr, *filletTransition = nullptr;
    QTableWidget *filletRadii = nullptr, *filletControlPoints = nullptr;
    QPushButton *addFilletPoint = nullptr, *removeFilletPoint = nullptr;
    // Face fillet (face sets 1 and 2) and full round (side set 1, center set, side set 2).
    QListWidget *filletFaceSet1 = nullptr, *filletCenterFaces = nullptr, *filletFaceSet2 = nullptr;
    QListWidget *activeFaceSet = nullptr;

    QComboBox *chamferMethod = nullptr;
    QDoubleSpinBox *chamferDistance = nullptr;
    QDoubleSpinBox *chamferDistance2 = nullptr;
    QDoubleSpinBox *chamferAngle = nullptr;
    QCheckBox *chamferFlip = nullptr;
    QListWidget *chamferEdges = nullptr;
    QComboBox *chamferReferenceFace = nullptr;
    QCheckBox *chamferPropagateTangent = nullptr;

    // Rib
    QDoubleSpinBox *ribThickness = nullptr;
    QComboBox *ribSide = nullptr;
    QComboBox *ribDirection = nullptr;
    QCheckBox *ribFlipMaterial = nullptr;

    // Repetition: LinearPattern, CircularPattern, Mirror
    QComboBox *patSeedKind = nullptr;
    QComboBox *patSeed = nullptr;
    QListWidget *patFaces = nullptr;
    QComboBox *linearDir1Ref = nullptr;
    QDoubleSpinBox *linearSpacing1 = nullptr;
    QSpinBox *linearCount1 = nullptr;
    QCheckBox *linearReverse1 = nullptr;
    QComboBox *linearDir2Ref = nullptr;
    QDoubleSpinBox *linearSpacing2 = nullptr;
    QSpinBox *linearCount2 = nullptr;
    QCheckBox *linearReverse2 = nullptr;

    QComboBox *circAxisRef = nullptr;
    QSpinBox *circCount = nullptr;
    QCheckBox *circEqualSpacing = nullptr;
    QDoubleSpinBox *circAngle = nullptr;
    QCheckBox *circReverse = nullptr;
    // Instances to Skip: one checkable row per copied instance ("i/j"); the seed has none.
    QListWidget *patSkip = nullptr;
    QStringList pendingSkip;
    void installPatternInstances();

    QComboBox *mirrorPlaneRef = nullptr;

    // Cosmetic Thread
    QComboBox *threadEdgeRef = nullptr;
    QLineEdit *threadDesignation = nullptr;
    QComboBox *threadStandard = nullptr;
    QComboBox *threadType = nullptr;
    QLineEdit *threadSize = nullptr;
    QComboBox *threadCatalogSize = nullptr;
    QCheckBox *threadInternal = nullptr;
    QDoubleSpinBox *threadMajorDia = nullptr;
    QDoubleSpinBox *threadMinorDia = nullptr;
    QDoubleSpinBox *threadPitch = nullptr;
    QComboBox *threadTermination = nullptr;
    QCheckBox *threadShadedDisplay = nullptr;
    QDoubleSpinBox *threadDepth = nullptr;
    QCborMap availableModelingInputs;
    void installHolePoints();
    void installHoleCatalog();
    void installThreadCatalog();
    void updateHoleCatalogSizing();
    void installPatternSeeds();
    void installFilletRadii();

    // Repair controls
    QComboBox *repairCandidate = nullptr;
    QPushButton *repairButton = nullptr;
    QPushButton *applyRepairButton = nullptr;

    // CM7 Derived Curve Controls
    bool isDerivedCurve = false, branchPreviewPending = false;
    QCborMap derivedDraftModel() const;
    void previewDerivedDraft();
    model::DerivedCurve curveDraft;
    QString currentCurveKind;

    // Projected Curve
    QComboBox *projectedMode = nullptr;
    QComboBox *projectedSketch1 = nullptr;
    QComboBox *projectedSketch2 = nullptr;
    QComboBox *projectedFaceSketch = nullptr;
    QListWidget *projectedFaces = nullptr;
    QComboBox *projectedVectorMode = nullptr;
    QComboBox *projectedDirection = nullptr;
    QSpinBox *projectedBranch = nullptr;
    QLabel *projectedBranchLabel = nullptr;
    QCheckBox *projectedReversed = nullptr;
    QDoubleSpinBox *projectedStartParam = nullptr;
    QDoubleSpinBox *projectedEndParam = nullptr;

    // Composite Curve
    QListWidget *compositeMembers = nullptr;
    QPushButton *compositeAddMember = nullptr;
    QPushButton *compositeRemoveMember = nullptr;
    QPushButton *compositeReverseMember = nullptr;
    QCheckBox *compositeClosed = nullptr;
    QLabel *compositeDiagnostic = nullptr;

    // Helix / Spiral
    QComboBox *helixMode = nullptr;
    QComboBox *helixAxis = nullptr;
    QComboBox *helixCenter = nullptr;
    QDoubleSpinBox *helixRadius = nullptr;
    QDoubleSpinBox *helixPitch = nullptr;
    QDoubleSpinBox *helixHeight = nullptr;
    QDoubleSpinBox *helixRevolutions = nullptr;
    QDoubleSpinBox *helixStartAngle = nullptr;
    QDoubleSpinBox *helixTaperAngle = nullptr;
    QCheckBox *helixClockwise = nullptr;

    // CM8 Controls
    // Shell
    QDoubleSpinBox *shellThickness = nullptr;
    QCheckBox *shellInward = nullptr;
    QListWidget *shellRemoveFaces = nullptr;
    QTableWidget *shellOverrides = nullptr;
    QPushButton *addShellOverride = nullptr;
    QPushButton *removeShellOverride = nullptr;

    // Sweep
    QComboBox *sweepProfileType = nullptr;
    QDoubleSpinBox *sweepDiameter = nullptr;
    QComboBox *sweepPath = nullptr;
    QCheckBox *sweepPathReverse = nullptr;
    QListWidget *sweepGuides = nullptr;
    QComboBox *sweepCornerTransition = nullptr;
    QComboBox *sweepStartTangency = nullptr;
    QComboBox *sweepEndTangency = nullptr;
    QSpinBox *sweepPreviewSections = nullptr;

    // Loft
    QComboBox *loftOutput = nullptr;
    QListWidget *loftSections = nullptr;
    QPushButton *addLoftSection = nullptr;
    QPushButton *removeLoftSection = nullptr;
    QPushButton *moveUpLoftSection = nullptr;
    QPushButton *moveDownLoftSection = nullptr;
    QComboBox *loftCenterline = nullptr;
    QCheckBox *loftCenterlineReverse = nullptr;
    QListWidget *loftGuides = nullptr;
    QTableWidget *loftConnectors = nullptr;
    QPushButton *addLoftConnector = nullptr;
    QPushButton *removeLoftConnector = nullptr;
    QComboBox *loftStartCondition = nullptr;
    QComboBox *loftEndCondition = nullptr;
    QComboBox *loftStartDirection = nullptr, *loftEndDirection = nullptr;
    QCheckBox *loftStartReverse = nullptr, *loftEndReverse = nullptr;
    QDoubleSpinBox *loftStartLength = nullptr, *loftEndLength = nullptr;
    QComboBox *activeLoftDirection = nullptr;
    // A face, edge or curve picked in the graphics area while a feature is edited: it toggles
    // the active face set, names the loft end direction or skips a pattern instance.
    QString lastPick;
    void pickedInGraphics(const QString &entity);

    void fieldsForKind();
    void showFieldsForKind();
    QCborArray definitions() const;
    QCborMap definitionModeling() const;
    QCborArray definitionsModeling() const;
    double unit() const;
    void invalidate();
    bool isCoreModelingDocument() const;
    void updateManipulator();

  public:
    explicit FeaturePanel(Client *client);
    void install(QCborMap active, bool idle);
    // Measure, density and display controls; hosted on the Evaluate page, not here.
    QWidget *evaluationTools() const {
        return evaluation;
    }
    void setAutoPreview(bool enabled) {
        autoPreviewOn = enabled;
        if (!enabled && autoPreview)
            autoPreview->stop();
    }
    bool autoPreviewEnabled() const {
        return autoPreviewOn;
    }
    void begin(QString kind, QString editId = {});
    void discard();
    bool active() const {
        return editing;
    }
    bool hasSolid() const {
        return !document.value("features").toArray().empty() ||
               (document.contains(QStringLiteral("modeling")) &&
                !document.value("modeling").toMap().value("intents").toArray().empty()) ||
               (document.contains(QStringLiteral("model_supports")) &&
                !document.value("model_supports").toMap().value("features").toArray().empty());
    }
    void preview();
    void finish();
    QCborMap latestResult() const {
        return result;
    }
    void setSelectedRegions(const QCborArray &regions) {
        currentRegions = regions;
        invalidate();
    }
    bool isModelingActive() const {
        return isModeling;
    }
    void setDepthFromManipulator(double depthMM);
    void setDepthFinishedFromManipulator(double depthMM);
    void setDraftAngleFromManipulator(double angleDeg);
    void setDraftAngleFinishedFromManipulator(double angleDeg);
    // Group header buttons by title, for tests and the PropertyManager chrome.
    QToolButton *groupHeader(const QString &title) const;

  protected:
    void keyPressEvent(QKeyEvent *event) override;

  signals:
    void editingChanged();
    void requestManipulator(QVector3D origin, QVector3D direction, double depthMM, bool reverse);
    void requestDraftManipulator(QVector3D origin, QVector3D normal, double angleDeg,
                                 double maximum = 89.9);
    void clearManipulatorRequested();
};
} // namespace cad
