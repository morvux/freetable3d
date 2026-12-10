// FreeTable3D : point d'entrée.

#include <QApplication>
#include <QMessageBox>
#include <QColor>
#include <QIcon>
#include <QElapsedTimer>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QSplashScreen>
#include <QThread>
#include <QStyleFactory>
#include <QtGlobal>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

#include <Standard_Failure.hxx>

#include "Icones.h"
#include "Modelisation.h"
#include "Traduction.h"
#include "MainWindow.h"

namespace
{

#ifdef _WIN32
// Sous Windows, une application graphique n'a pas de console : tout ce qui est écrit sur la sortie
// d'erreur (messages, journal de diagnostic, rapport de plantage) va dans %TEMP%\freetable3d.log.
LONG WINAPI gestionnairePlantage(EXCEPTION_POINTERS* info)
{
    std::fprintf(stderr, "\n[PLANTAGE] code 0x%08lX a l'adresse %p\n",
                 static_cast<unsigned long>(info->ExceptionRecord->ExceptionCode),
                 info->ExceptionRecord->ExceptionAddress);
    void*        pile[48];
    const USHORT n = CaptureStackBackTrace(0, 48, pile, nullptr);
    for (USHORT i = 0; i < n; ++i)
    {
        HMODULE module = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                               | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(pile[i]), &module);
        char nom[MAX_PATH] = "?";
        if (module)
            GetModuleFileNameA(module, nom, MAX_PATH);
        const char* court = std::strrchr(nom, '\\');
        std::fprintf(stderr, "  #%u %p  %s + 0x%llx\n", static_cast<unsigned>(i), pile[i],
                     court ? court + 1 : nom,
                     static_cast<unsigned long long>(static_cast<char*>(pile[i])
                                                     - reinterpret_cast<char*>(module)));
    }
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}

void preparerJournalWindows()
{
    const char*       temp = std::getenv("TEMP");
    const std::string chemin = std::string(temp ? temp : ".") + "\\freetable3d.log";
    // Fichier limité : au-delà de 1 Mo, on repart de zéro
    if (FILE* f = std::fopen(chemin.c_str(), "rb"))
    {
        std::fseek(f, 0, SEEK_END);
        const long taille = std::ftell(f);
        std::fclose(f);
        if (taille > 1000000)
            std::remove(chemin.c_str());
    }
    if (std::freopen(chemin.c_str(), "a", stderr))
        std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::fprintf(stderr, "\n=== FreeTable3D %s ===\n", FREETABLE3D_VERSION);
    SetUnhandledExceptionFilter(gestionnairePlantage);
    modelisation::activerProtectionCalculs();
}
#endif

// Thème sombre cohérent avec la vue 3D ; l'orange est la couleur de sélection du logiciel.
void appliquerTheme(QApplication& application)
{
    application.setStyle(QStyleFactory::create("Fusion"));

    const QColor fond(0x23, 0x27, 0x2e);
    const QColor fondClair(0x2c, 0x32, 0x3b);
    const QColor champ(0x1b, 0x1f, 0x25);
    const QColor texte(0xe3, 0xe8, 0xef);
    const QColor accent(0xff, 0x8a, 0x3d);

    QPalette palette;
    palette.setColor(QPalette::Window, fond);
    palette.setColor(QPalette::WindowText, texte);
    palette.setColor(QPalette::Base, champ);
    palette.setColor(QPalette::AlternateBase, fondClair);
    palette.setColor(QPalette::ToolTipBase, fondClair);
    palette.setColor(QPalette::ToolTipText, texte);
    palette.setColor(QPalette::Text, texte);
    palette.setColor(QPalette::Button, fondClair);
    palette.setColor(QPalette::ButtonText, texte);
    palette.setColor(QPalette::BrightText, QColor(0xff, 0x5a, 0x5a));
    palette.setColor(QPalette::Link, accent);
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, QColor(0x14, 0x16, 0x1a));
    palette.setColor(QPalette::PlaceholderText, QColor(0x8a, 0x93, 0x9f));
    palette.setColor(QPalette::Disabled, QPalette::Text, QColor(0x6c, 0x74, 0x80));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(0x6c, 0x74, 0x80));
    palette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(0x6c, 0x74, 0x80));
    application.setPalette(palette);

    application.setStyleSheet(R"(
        QToolBar { background: #2c323b; border: none; border-bottom: 1px solid #14171b; spacing: 3px; padding: 4px; }
        QToolBar::separator { background: #444c58; width: 1px; margin: 4px 6px; }
        QToolButton { border: 1px solid transparent; border-radius: 6px; padding: 4px; }
        QToolButton:hover { background: #3a424e; border-color: #4f5967; }
        QToolButton:checked { background: #4a3727; border-color: #ff8a3d; }
        QToolButton:pressed { background: #55402d; }
        QToolButton:disabled { opacity: 0.4; }
        QMenuBar { background: #23272e; }
        QMenuBar::item:selected { background: #3a424e; border-radius: 4px; }
        QMenu { background: #2c323b; border: 1px solid #14171b; padding: 4px; }
        QMenu::item { padding: 5px 22px; border-radius: 4px; }
        QMenu::item:selected { background: #ff8a3d; color: #14161a; }
        QDockWidget { font-weight: bold; }
        QDockWidget::title { background: #2c323b; padding: 6px; border-bottom: 1px solid #14171b; }
        QGroupBox { border: 1px solid #3b434f; border-radius: 8px; margin-top: 14px; padding: 8px; font-weight: bold; }
        QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; color: #ff8a3d; }
        QGroupBox QLabel, QGroupBox QCheckBox { font-weight: normal; }
        QPushButton { background: #333a44; border: 1px solid #4a5360; border-radius: 6px; padding: 5px 10px; }
        QPushButton:hover { background: #3f4753; border-color: #ff8a3d; }
        QPushButton:pressed { background: #4a3727; }
        QPushButton:disabled { color: #6c7480; background: #2a2f37; border-color: #373e48; }
        QDoubleSpinBox, QSpinBox, QComboBox, QLineEdit { background: #1b1f25; border: 1px solid #3b434f; border-radius: 5px; padding: 3px 6px; }
        QDoubleSpinBox:focus, QSpinBox:focus, QComboBox:focus, QLineEdit:focus { border-color: #ff8a3d; }
        QDoubleSpinBox:disabled { color: #6c7480; background: #22262d; }
        QComboBox { combobox-popup: 0; }
        QComboBox QAbstractItemView { background: #2c323b; color: #e3e8ef; border: 1px solid #14171b; selection-background-color: #ff8a3d; selection-color: #14161a; outline: 0; }
        QComboBox QAbstractItemView::item { padding: 4px 8px; min-height: 22px; color: #e3e8ef; }
        QComboBox QAbstractItemView::item:hover { background: #3a424e; color: #e3e8ef; }
        QComboBox QAbstractItemView::item:selected { background: #ff8a3d; color: #14161a; }
        QListWidget { background: #1b1f25; border: none; padding: 4px; }
        QListWidget::item { padding: 5px 8px; border-radius: 4px; }
        QListWidget::item:selected { background: #ff8a3d; color: #14161a; }
        QListWidget::item:hover:!selected { background: #2f3640; }
        QStatusBar { background: #1b1f25; color: #aab3bf; }
        QToolTip { background: #2c323b; color: #e3e8ef; border: 1px solid #ff8a3d; padding: 4px; }
        QScrollBar:vertical { background: #23272e; width: 10px; }
        QScrollBar::handle:vertical { background: #444c58; border-radius: 5px; min-height: 24px; }
        QScrollBar::add-line, QScrollBar::sub-line { height: 0; }
    )");
}

// Filet de sécurité : une exception d'OpenCascade (ou de la bibliothèque standard) qui échappe à un
// traitement d'événement faisait quitter brutalement le logiciel. Elle est maintenant interceptée :
// on prévient, et le travail en cours n'est pas perdu.
class Application : public QApplication
{
public:
    using QApplication::QApplication;

    bool notify(QObject* destinataire, QEvent* evenement) override
    {
        try
        {
            return QApplication::notify(destinataire, evenement);
        }
        catch (const Standard_Failure& e)
        {
            signaler(QString::fromUtf8(e.GetMessageString() ? e.GetMessageString() : "erreur de géométrie"));
        }
        catch (const std::exception& e)
        {
            signaler(QString::fromUtf8(e.what()));
        }
        return false;
    }

private:
    void signaler(const QString& detail)
    {
        std::fprintf(stderr, "[erreur] exception interceptée : %s\n", detail.toUtf8().constData());
        if (m_enCours)
            return;
        m_enCours = true;
        QMessageBox::warning(nullptr, tr("FreeTable3D"),
                             tr("Cette opération a échoué sur cette pièce (%1).\n"
                                "La pièce n'a pas été modifiée. Pensez à enregistrer votre travail.")
                                 .arg(detail));
        m_enCours = false;
    }

    bool m_enCours = false;
};

} // namespace

int main(int argc, char* argv[])
{
#ifdef _WIN32
    preparerJournalWindows();
#endif
#ifdef Q_OS_LINUX
    // Xw_Window d'OpenCascade a besoin d'une fenêtre X11, y compris sous Wayland.
    qputenv("QT_QPA_PLATFORM", "xcb");
#endif

    Application application(argc, argv);
    application.setApplicationName("FreeTable3D");
    application.setOrganizationName("FreeTable3D");
    application.setDesktopFileName("freetable3d");
    {
        // Icône de la fenêtre : celle du logiciel, à défaut un cube dessiné par le programme
        QIcon icone(QStringLiteral(":/icone.png"));
        if (icone.isNull())
            icone = icones::creer("cube");
        application.setWindowIcon(icone);
    }
    traduction::installer(application);
    appliquerTheme(application);

    // Écran de démarrage : le logo reste affiché au moins 2 s avant l'ouverture de la fenêtre
    QElapsedTimer     chronoDemarrage;
    QSplashScreen*    accueil = nullptr;
    chronoDemarrage.start();
    {
        const QPixmap logo(QStringLiteral(":/icone.png"));
        if (!logo.isNull())
        {
            QPixmap fond(380, 420);
            fond.fill(Qt::transparent);
            QPainter p(&fond);
            p.setRenderHint(QPainter::Antialiasing);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            // Carte à coins arrondis
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(24, 26, 31));
            p.drawRoundedRect(fond.rect(), 36, 36);
            // Logo à coins arrondis
            QPainterPath masque;
            masque.addRoundedRect(QRectF(46, 24, 288, 288), 56, 56);
            p.save();
            p.setClipPath(masque);
            p.drawPixmap(46, 24, logo.scaled(288, 288, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            p.restore();
            // Mention discrète sous le logo : petite, non grasse, gris atténué
            p.setPen(QColor(140, 145, 155));
            QFont police = p.font();
            police.setPointSize(10);
            police.setBold(false);
            police.setLetterSpacing(QFont::AbsoluteSpacing, 1.0);
            p.setFont(police);
            p.drawText(QRect(0, 335, fond.width(), 30), Qt::AlignCenter, QStringLiteral("Powered for LINUX"));
            p.end();
            accueil = new QSplashScreen(fond, Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint);
            accueil->setAttribute(Qt::WA_TranslucentBackground);
            accueil->show();
            application.processEvents();
        }
    }

    MainWindow fenetre;

    if (accueil)
    {
        while (chronoDemarrage.elapsed() < 2000)
        {
            application.processEvents();
            QThread::msleep(10);
        }
        fenetre.show();
        accueil->finish(&fenetre);
        delete accueil;
    }
    else
        fenetre.show();

    return application.exec();
}
