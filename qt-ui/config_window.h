#pragma once

#include "noctalia_widgets.h"

#include <QDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>

class FocusManager;
class UmbrielController;

class ConfigWindow : public QDialog {
    Q_OBJECT
public:
    explicit ConfigWindow(FocusManager *focus, UmbrielController *umbriel, QWidget *parent = nullptr);

    void reloadAll();

private slots:
    void onSaveShimejiConfig();
    void onSaveFocusConfig();
    void onSaveUmbrielConfig();
    void onSummonSelected();
    void onImportPng();
    void onImportArchive();
    void onSearchChanged(const QString &query);
    void refreshFocusSummary();

private:
    QWidget *wrapPage(const QString &title, const QList<NoctaliaCard *> &cards, QWidget *extraFooter = nullptr);
    QWidget *buildAppearancePage();
    QWidget *buildPhysicsPage();
    QWidget *buildFocusPage();
    QWidget *buildWindowIntegrationPage();
    QWidget *buildMascotsPage();
    void selectNav(int index);
    void reloadPrototypes();
    void reloadStickyNotes();

    FocusManager *m_focus;
    UmbrielController *m_umbriel;

    QLineEdit *m_searchInput = nullptr;
    QList<QPushButton *> m_navButtons;
    QStackedWidget *m_stack = nullptr;
    QList<NoctaliaCard *> m_allCards;

    // Appearance controls
    QDoubleSpinBox *m_scaleSpin = nullptr;
    QDoubleSpinBox *m_opacitySpin = nullptr;
    NoctaliaSegmentedControl *m_interpSeg = nullptr;
    QSpinBox *m_interpSpin = nullptr;
    QSpinBox *m_limitSpin = nullptr;
    NoctaliaSegmentedControl *m_layerSeg = nullptr;
    QLabel *m_petStatusLabel = nullptr;

    // Physics & Interaction switches
    NoctaliaSwitch *m_draggingSwitch = nullptr;
    NoctaliaSwitch *m_breedingSwitch = nullptr;
    NoctaliaSwitch *m_cursorSwitch = nullptr;
    NoctaliaSwitch *m_dragMultiSwitch = nullptr;
    NoctaliaSwitch *m_throwMultiSwitch = nullptr;
    NoctaliaSwitch *m_unifiedSwitch = nullptr;
    NoctaliaSwitch *m_dismissAnimSwitch = nullptr;
    NoctaliaSwitch *m_affordancesSwitch = nullptr;
    NoctaliaSwitch *m_tabletsSwitch = nullptr;

    // Focus controls
    QSpinBox *m_studySpin = nullptr;
    QSpinBox *m_breakSpin = nullptr;
    NoctaliaSwitch *m_autoLoopSwitch = nullptr;
    NoctaliaSwitch *m_notifySwitch = nullptr;
    NoctaliaSegmentedControl *m_cornerSeg = nullptr;
    QLabel *m_focusLiveLabel = nullptr;

    // Mascots controls
    QListWidget *m_protoList = nullptr;
    QLabel *m_mascotStatusLabel = nullptr;

    // Umbriel window integration controls
    QLabel *m_activeWinLabel = nullptr;
    NoctaliaSwitch *m_antiDistractionSwitch = nullptr;
    QLineEdit *m_blacklistEdit = nullptr;
    NoctaliaSwitch *m_appAwareSwitch = nullptr;
    QLineEdit *m_codingAppsEdit = nullptr;
    NoctaliaSwitch *m_effectsSwitch = nullptr;
    NoctaliaSwitch *m_impactEffectSwitch = nullptr;
    NoctaliaSwitch *m_phaseEffectSwitch = nullptr;
    NoctaliaSwitch *m_spotlightSwitch = nullptr;
    QDoubleSpinBox *m_spotlightDimSpin = nullptr;
    NoctaliaSwitch *m_smartDodgeSwitch = nullptr;
    NoctaliaSwitch *m_splitPrankSwitch = nullptr;
    NoctaliaSwitch *m_mediaDanceSwitch = nullptr;
    QListWidget *m_notesList = nullptr;
};
