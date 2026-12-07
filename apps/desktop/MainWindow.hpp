#pragma once
#include "CommandRegistry.hpp"
#include "diagnostics/Journal.hpp"
#include "domain/WorkspaceState.hpp"
#include "model/DatumGeometry.hpp"
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QSet>
#include <QSettings>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTreeWidget>
#include <memory>
#include <optional>
namespace cad {
class Client;
class Viewport;
class SketchPanel;
class FeaturePanel;
class HistoryPanel;
class AssemblyPanel;
class DrawingPanel;
class DrawingCanvas;
class MainWindow : public QMainWindow {
    Q_OBJECT
    CommandRegistry commands;
    std::unique_ptr<QSettings> settings;
    Client *client = nullptr;
    Viewport *viewport = nullptr;
    SketchPanel *sketchPanel = nullptr;
    FeaturePanel *featurePanel = nullptr;
    HistoryPanel *historyPanel = nullptr;
    AssemblyPanel *assemblyPanel = nullptr;
    DrawingPanel *drawingPanel = nullptr;
    DrawingCanvas *drawingCanvas = nullptr;
    std::unique_ptr<diagnostics::Journal> journal;
    void buildInteractionUI(QString settingsFile);
    void nameAccessibleWidgets();
    void buildDrawingUI();
    void refreshDrawingUI();
    void buildAssemblyUI();
    void refreshAssemblyUI();
    void refreshFeatures();
    void buildDatumUI();
    void refreshDatumUI();
    void buildEvaluationUI();
    void refreshEvaluationUI();
    void syncViewportSupports();
    void selectDatum(QString id);
    void setDatumVisible(QString id, bool visible);
    QString datumKey() const;
    QTreeWidget *datumTree = nullptr;
    QLabel *datumInfo = nullptr;
    QMap<QString, model::DatumGeometry> datumGeometry;
    QMap<QString, QString> datumLabels;
    QMap<QString, QMap<QString, bool>> datumVisibility;
    QString datumScope, selectedDatum, datumRequestedKey, datumResultKey;
    QCborArray acceptedDatums, acceptedSections;
    friend class SectionViewDialog;
    QByteArray datumProjection;
    bool syncingDatums = false;
    QTreeWidget *tree = nullptr;
    QTabWidget *commandTabs = nullptr;
    QStackedWidget *propertyPages = nullptr;
    QByteArray treeProjection;
    QString treeActiveDocument;
    QLabel *editContext = nullptr;
    bool wasSketchEditing = false;
    bool exchangeShown = false;
    void buildCommandTabs();
    void refreshCommandTabs();
    QTabBar *documents = nullptr;
    QLabel *status = nullptr;
    QLabel *notice = nullptr;
    QLineEdit *search = nullptr;
    QDoubleSpinBox *widthInput = nullptr, *heightInput = nullptr, *depthInput = nullptr;
    QComboBox *filter = nullptr, *viewMode = nullptr;
    bool syncing = false, recoveryChecked = false;
    QLineEdit *documentName = nullptr, *parameterName = nullptr;
    QComboBox *documentUnits = nullptr, *parameterDimension = nullptr, *parameterUnit = nullptr;
    QDoubleSpinBox *parameterValue = nullptr;
    QLabel *documentInfo = nullptr;
    void buildExchangeUI();
    void buildProjectUI();
    void refreshProjectUI();
    bool confirmRecoverable(QString action);
    // Opening a STEP/IGES file creates a new Part project, then imports the
    // source into it once the worker reports the project installed.
    struct PendingOpen {
        QString path, format, healing;
        bool created = false;
    };
    std::optional<PendingOpen> pendingOpen;
    bool frameOpenedFile = false;
    void openNeutral(QString path, QString format);
    void continueOpen();
    void chooseSave(bool saveAs = false);
    void showRecoveries(QCborArray offers);
    void buildFrame();
    void refresh();
    void rebuildTree();
    void buildFeatureTree();
    void buildPartHistory(QTreeWidgetItem *row, const QCborMap &document,
                          const QString &selectedKey, const QSet<QString> &expanded);
    void arrangeSolidWorksMenus();
    static QString welcomeText();
    void syncSketchCamera();
    bool featureCommandActive = false; // Previous refresh had a feature PropertyManager open
    void syncViewportSketches(const QCborMap &active, bool show);
    // SolidWorks Hide/Show for sketches in the graphics area, per document. Sketches no
    // feature absorbed are shown by default; absorbed profile sketches are hidden. A
    // choice applies to the sketch's current state: a feature absorbing a shown sketch
    // hides it again, as in SolidWorks.
    QMap<QString, QMap<QString, bool>> sketchVisibility;
    static QString sketchVisibilityKey(const QString &sketch, bool absorbed) {
        return absorbed ? sketch + QStringLiteral("#absorbed") : sketch;
    }
    bool sketchShown(const QString &document, const QString &sketch, bool absorbed) const {
        return sketchVisibility.value(document).value(sketchVisibilityKey(sketch, absorbed),
                                                      !absorbed);
    }
    void setSketchShown(const QString &sketch, bool absorbed, bool shown);
    // SP-N: Hide/Show choices for sketches and datums are kept per document in the user's
    // settings, never in the model (CM4: display state does not change definitions,
    // revisions, history or the saved file). Loaded once per document per project.
    QString displayProject;
    QSet<QString> displayLoaded;
    void loadDisplayState();
    void saveDisplayState();
    QTreeWidgetItem *sketchTreeItem(const QString &sketch) const;
    void showFeatureTreeMenu(const QPoint &position);
    // SolidWorks Suppress/Unsuppress/Delete for a modeling intent (CM5+ features), with
    // parent/child handling (features::IntentEdits). Suppress/Unsuppress also take sketch,
    // curve and datum ids, with parents and children across both (model::suppressPart, SP-Q).
    struct IntentChange {
        QString id, action, name; // action: Suppress, Unsuppress, UnsuppressDependents, Delete
        bool children = false, absorbed = false; // Delete child / absorbed features
        bool history = false; // A history (Module 5) feature rather than a modeling intent
    };
    QString pendingIntentChange;
    std::optional<IntentChange> deferredIntentChange; // Waits for the worker to settle.
    void changeIntent(const IntentChange &change);
    void reportIntentChange();
    void confirmDeleteIntent(const QString &id, const QString &name);
    // SP-P: the same SolidWorks Suppress/Unsuppress/Delete for history features, committed
    // through CommitHistory (evaluation::suppressFeatures / evaluation::change).
    void changeHistoryFeature(const IntentChange &change);
    void confirmDeleteHistoryFeature(const QString &id, const QString &name);
    // SolidWorks rollback bar. `first` is the first rolled-back row (feature, sketch, curve or
    // datum, model::rollPart); empty rolls to the end. Each document remembers the previous
    // position for Roll to Previous.
    QHash<QString, QString> previousRollback;
    void rollTo(const QString &first, const QString &description);
    QTreeWidgetItem *rollbackBarItem() const;
    QObject *rollbackDrag = nullptr;
    QString featureTreeName(const QString &feature) const;
    // SolidWorks Rename (F2 or the menu), edited in place in the FeatureManager, for
    // modeling features and sketches (SP-L). Legacy features rename in the history panel.
    struct TreeRename {
        QString role, id, previous, key; // key: the row's KeyRole
    };
    std::optional<TreeRename> renaming;
    std::optional<std::pair<TreeRename, QString>> deferredRename; // Waits for the worker.
    void renameTreeItem(QTreeWidgetItem *item);
    // SolidWorks Parent/Child Relationships (read-only), from model::parentChild (SP-M).
    void showParentChild(QTreeWidgetItem *item);
    void commitTreeRename(const TreeRename &rename, const QString &text);
    void editTreeItem(QTreeWidgetItem *item);
    // Edit Sketch/Edit Feature asked for while selecting the row still has the worker busy:
    // the row's KeyRole, opened once the worker settles instead of being dropped.
    QString deferredEdit;
    void choose(const Selection &selection);

  public:
    explicit MainWindow(QString settingsFile = {}, QWidget *parent = nullptr,
                        QString recoveryRoot = {});
    ~MainWindow() override;
    const WorkspaceState &state() const;
    Client *workerClient() const {
        return client;
    }
    Viewport *sceneView() const {
        return viewport;
    }
    QAction *command(QString id) const {
        return commands.get(id);
    }
    void saveLayout();

  protected:
    void closeEvent(QCloseEvent *event) override;
};
} // namespace cad
