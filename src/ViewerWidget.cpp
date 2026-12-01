#include "ViewerWidget.h"

#include <algorithm>
#include <algorithm>
#include <array>
#include <functional>
#include <cstdio>
#include <string>
#include <cmath>
#include <cstddef>

#include <QCursor>
#include <QEvent>
#include <QInputDialog>
#include <QLocale>
#include <QRegularExpression>
#include <QMouseEvent>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QMoveEvent>
#include <QWheelEvent>
#include <QWindow>

#include <AIS_SelectionScheme.hxx>
#include <Aspect_DisplayConnection.hxx>
#include <Aspect_TypeOfLine.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Graphic3d_Camera.hxx>
#include <Graphic3d_ZLayerId.hxx>
#include <Geom_CartesianPoint.hxx>
#include <SelectMgr_SortCriterion.hxx>
#include <SelectMgr_ViewerSelector.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TopoDS_Vertex.hxx>
#include <Standard_Failure.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <BRepGProp.hxx>
#include <TopExp_Explorer.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <GeomAbs_CurveType.hxx>
#include <GeomAbs_SurfaceType.hxx>
#include <Graphic3d_GraphicDriver.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <Aspect_GradientFillMethod.hxx>
#include <Graphic3d_NameOfMaterial.hxx>
#include <Prs3d_Drawer.hxx>
#include <Prs3d_LineAspect.hxx>
#include <Prs3d_ShadingAspect.hxx>
#include <Graphic3d_AspectFillArea3d.hxx>
#include <Aspect_PolygonOffsetMode.hxx>
#include <Prs3d_TypeOfHighlight.hxx>
#include <Quantity_Color.hxx>
#include <StdSelect_BRepOwner.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopoDS.hxx>
#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Trsf.hxx>

#include "Modelisation.h"

#ifdef _WIN32
#include <WNT_Window.hxx>
#else
#include <Xw_Window.hxx>
#endif

namespace
{

// Texte décrivant une pièce, une face ou une arête (dimensions en mm).
QString decrire(const TopoDS_Shape& forme)
{
    const QLocale lieu;
    auto nombre = [&lieu](double valeur) { return lieu.toString(valeur, 'f', 2); };
    GProp_GProps proprietes;

    switch (forme.ShapeType())
    {
    case TopAbs_FACE:
    {
        BRepGProp::SurfaceProperties(forme, proprietes);
        QString genre;
        switch (BRepAdaptor_Surface(TopoDS::Face(forme)).GetType())
        {
        case GeomAbs_Plane:    genre = QObject::tr("plane"); break;
        case GeomAbs_Cylinder: genre = QObject::tr("cylindrique"); break;
        case GeomAbs_Sphere:   genre = QObject::tr("sphérique"); break;
        case GeomAbs_Cone:     genre = QObject::tr("conique"); break;
        case GeomAbs_Torus:    genre = QObject::tr("torique"); break;
        default:               genre = QObject::tr("gauche"); break;
        }
        return QObject::tr("Face %1 · aire %2 mm²").arg(genre, nombre(proprietes.Mass()));
    }

    case TopAbs_EDGE:
    {
        BRepGProp::LinearProperties(forme, proprietes);
        QString genre;
        switch (BRepAdaptor_Curve(TopoDS::Edge(forme)).GetType())
        {
        case GeomAbs_Line:   genre = QObject::tr("droite"); break;
        case GeomAbs_Circle: genre = QObject::tr("circulaire"); break;
        default:             genre = QObject::tr("courbe"); break;
        }
        return QObject::tr("Arête %1 · longueur %2 mm").arg(genre, nombre(proprietes.Mass()));
    }

    default:
    {
        Bnd_Box boite;
        BRepBndLib::Add(forme, boite);
        double xmin = 0, ymin = 0, zmin = 0, xmax = 0, ymax = 0, zmax = 0;
        if (!boite.IsVoid())
            boite.Get(xmin, ymin, zmin, xmax, ymax, zmax);

        BRepGProp::VolumeProperties(forme, proprietes);
        return QObject::tr("Pièce · %1 × %2 × %3 mm · volume %4 mm³")
            .arg(nombre(xmax - xmin), nombre(ymax - ymin), nombre(zmax - zmin),
                 nombre(proprietes.Mass()));
    }
    }
}

} // namespace

ViewerWidget::ViewerWidget(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_PaintOnScreen);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_NativeWindow);
    setBackgroundRole(QPalette::NoRole);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(400, 300);

    // Pilote graphique OpenGL
    Handle(Aspect_DisplayConnection) connexion = new Aspect_DisplayConnection();
    Handle(OpenGl_GraphicDriver) pilote = new OpenGl_GraphicDriver(connexion);

    // Scène (viewer) et contexte de sélection/affichage
    m_viewer = new V3d_Viewer(pilote);
    m_viewer->SetDefaultLights();
    m_viewer->SetLightOn();
    m_contexte = new AIS_InteractiveContext(m_viewer);

    // Couleurs de surbrillance : par défaut elles sont trop proches de la couleur
    // des pièces. Survol = gris foncé, sélection = orange vif, avec des lignes
    // épaisses pour bien voir les arêtes.
    // Le décalage de profondeur (polygon offset) évite que la surbrillance et la face
    // d'origine, situées au même endroit, se disputent les pixels (scintillement,
    // surtout autour des perçages). La surbrillance de survol passe devant celle de
    // sélection, qui passe elle-même devant la pièce.
    auto configurerSurbrillance = [this](Prs3d_TypeOfHighlight type, const Quantity_Color& couleur,
                                         float decalage) {
        const Handle(Prs3d_Drawer)& style = m_contexte->HighlightStyle(type);
        style->SetColor(couleur);
        style->SetDisplayMode(AIS_Shaded);
        style->SetFaceBoundaryDraw(false);
        style->SetLineAspect(new Prs3d_LineAspect(couleur, Aspect_TOL_SOLID, 3.0));
        style->SetWireAspect(new Prs3d_LineAspect(couleur, Aspect_TOL_SOLID, 3.0));

        Handle(Prs3d_ShadingAspect) ombrage = new Prs3d_ShadingAspect();
        ombrage->SetColor(couleur);
        ombrage->Aspect()->SetPolygonOffsets(Aspect_POM_Fill, -decalage, -decalage);
        style->SetShadingAspect(ombrage);
    };
    const Quantity_Color grisSurvol(0.33, 0.35, 0.40, Quantity_TOC_RGB);
    const Quantity_Color orangeSelection(1.00, 0.42, 0.00, Quantity_TOC_RGB);

    // OpenCascade utilise des styles distincts selon que l'élément est un objet
    // entier (Dynamic / Selected) ou une partie d'un objet, face ou arête
    // (LocalDynamic / LocalSelected) : il faut régler les quatre.
    configurerSurbrillance(Prs3d_TypeOfHighlight_Dynamic, grisSurvol, 8.0f);
    configurerSurbrillance(Prs3d_TypeOfHighlight_LocalDynamic, grisSurvol, 8.0f);
    configurerSurbrillance(Prs3d_TypeOfHighlight_Selected, orangeSelection, 5.0f);
    configurerSurbrillance(Prs3d_TypeOfHighlight_LocalSelected, orangeSelection, 5.0f);

    // Vue : créée ici, mais rattachée à la fenêtre native seulement à l'affichage
    // (voir attacherFenetre) : à ce moment le widget est enfin à sa place dans la fenêtre.
    m_vue = m_viewer->CreateView();
#ifdef _WIN32
    // Windows : comportement d'origine (rattachement immédiat), qui fonctionne bien.
    attacherFenetre();
#endif

    // Grille millimétrique (±100 mm au départ, ajustée ensuite à la taille du plateau) : lignes fines au mm, lignes marquées tous les 10 mm
    m_grille = new GrilleAxes(100, 1, 10);
    m_contexte->Display(m_grille, 0, -1, false);
}

int ViewerWidget::modeOcct() const
{
    switch (m_mode)
    {
    case ModeSelection::Face:  return AIS_Shape::SelectionMode(TopAbs_FACE);
    case ModeSelection::Arete: return AIS_Shape::SelectionMode(TopAbs_EDGE);
    case ModeSelection::Piece: break;
    }
    return 0; // mode 0 : l'objet entier
}

int ViewerWidget::idPieceDe(const Handle(AIS_InteractiveObject)& objet) const
{
    for (const ObjetAffiche& affiche : m_objets)
    {
        if (affiche.objet.get() == objet.get())
            return affiche.idPiece;
    }
    return 0;
}

void ViewerWidget::afficherDocument(const Document& document)
{
    effacerParoisFines();
    m_centresPieces.clear();
    m_dernierSurvol.Nullify();
    for (const ObjetAffiche& affiche : m_objets)
        m_contexte->Remove(affiche.objet, false);
    m_objets.clear();

    for (const Piece& piece : document.pieces())
    {
        Handle(AIS_Shape) objet = new AIS_Shape(piece.forme);
        objet->SetMaterial(Graphic3d_NameOfMaterial_Plastified); // d'abord la matière,
        objet->SetColor(Quantity_Color(0.62, 0.70, 0.80, Quantity_TOC_RGB)); // puis la couleur

        // Arêtes dessinées en sombre : on distingue les faces et on voit les arêtes à choisir.
        objet->Attributes()->SetFaceBoundaryDraw(true);
        objet->Attributes()->SetFaceBoundaryAspect(
            new Prs3d_LineAspect(Quantity_NOC_BLACK, Aspect_TOL_SOLID, 1.5));

        m_contexte->Display(objet, AIS_Shaded, modeOcct(), false);
        m_objets.push_back({piece.id, objet});
    }
    if (m_mesureActive)
        activerModesMesure();
    actualiserMesure(document); // la mesure suit les pièces déplacées ou modifiées
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::afficherPlateau(bool visible, double x, double y, double z)
{
    if (!m_plateau.IsNull())
    {
        m_contexte->Remove(m_plateau, false);
        m_plateau.Nullify();
    }
    if (!m_volumePlateau.IsNull())
    {
        m_contexte->Remove(m_volumePlateau, false);
        m_volumePlateau.Nullify();
    }

    // La grille couvre exactement le plateau (100 mm de demi-côté par défaut sans plateau)
    const bool plateauValide = visible && x > 0.0 && y > 0.0 && z > 0.0;
    if (!m_grille.IsNull()
        && m_grille->definirTaille(plateauValide ? static_cast<int>(std::ceil(x / 2.0)) : 100,
                                   plateauValide ? static_cast<int>(std::ceil(y / 2.0)) : 100)
        && m_contexte->IsDisplayed(m_grille))
        m_contexte->Redisplay(m_grille, false, true);

    if (plateauValide)
    {
        // Plateau : dalle fine sous Z = 0 (évite de se confondre avec la grille), translucide
        m_plateau = new AIS_Shape(BRepPrimAPI_MakeBox(gp_Pnt(-x / 2.0, -y / 2.0, -0.3), x, y, 0.3).Shape());
        m_plateau->SetColor(Quantity_Color(0.25, 0.65, 0.45, Quantity_TOC_RGB));
        m_plateau->SetTransparency(0.6);
        m_contexte->Display(m_plateau, AIS_Shaded, -1, false);

        // Volume d'impression : contour filaire
        m_volumePlateau = new AIS_Shape(BRepPrimAPI_MakeBox(gp_Pnt(-x / 2.0, -y / 2.0, 0.0), x, y, z).Shape());
        m_volumePlateau->SetColor(Quantity_Color(0.35, 0.85, 0.55, Quantity_TOC_RGB));
        m_volumePlateau->SetWidth(1.5);
        m_contexte->Display(m_volumePlateau, AIS_WireFrame, -1, false);
    }
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::afficherGrille(bool visible)
{
    if (visible)
        m_contexte->Display(m_grille, 0, -1, true);
    else
        m_contexte->Erase(m_grille, true);
}

void ViewerWidget::definirAimantation(double pasMm)
{
    m_pasAimantation = pasMm;
}

void ViewerWidget::definirOutilRotation(bool actif)
{
    m_outilRotation = actif;
}

void ViewerWidget::definirAxeRotation(AxeRotation axe)
{
    m_axe = axe;
}

void ViewerWidget::definirAimantationAngle(double pasDegres)
{
    m_pasAngle = pasDegres;
}

void ViewerWidget::selectionnerPieces(const std::vector<int>& ids)
{
    m_contexte->ClearSelected(false);
    for (const ObjetAffiche& affiche : m_objets)
    {
        if (std::find(ids.begin(), ids.end(), affiche.idPiece) != ids.end())
            m_contexte->AddOrRemoveSelected(affiche.objet, false);
    }
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::recadrer()
{
    if (!m_fenetreAttachee)
        return; // sera fait au premier affichage
    // On cadre sur les pièces seules : la grille, plus grande, ne doit pas
    // empêcher de zoomer sur une petite pièce.
    Bnd_Box boite;
    for (const ObjetAffiche& affiche : m_objets)
        boite.Add(affiche.objet->BoundingBox());

    if (boite.IsVoid())
        boite.Update(-60.0, -60.0, -10.0, 60.0, 60.0, 60.0); // aperçu de la zone de travail

    m_vue->FitAll(boite, 0.1, false);
    m_vue->ZFitAll();
    ajusterGrilleFine();
    m_vue->Redraw();
}

void ViewerWidget::orienterVue(V3d_TypeOfOrientation orientation)
{
    m_vue->SetProj(orientation);
    recadrer();
}

void ViewerWidget::definirModeSelection(ModeSelection mode)
{
    m_mode = mode;
    if (m_mesureActive)
        arreterMesure();

    // Faces : surfaces étendues, une tolérance de 1 pixel évite d'hésiter entre deux faces
    // voisines près d'une arête. Arêtes et pièces gardent la tolérance par défaut (2).
    m_contexte->SetPixelTolerance(mode == ModeSelection::Face ? 1 : 2);

    m_contexte->ClearSelected(false);
    for (const ObjetAffiche& affiche : m_objets)
    {
        m_contexte->Deactivate(affiche.objet);
        m_contexte->Activate(affiche.objet, modeOcct());
    }
    m_contexte->UpdateCurrentViewer();
}

std::vector<ElementSelectionne> ViewerWidget::selection() const
{
    std::vector<ElementSelectionne> resultat;

    for (m_contexte->InitSelected(); m_contexte->MoreSelected(); m_contexte->NextSelected())
    {
        Handle(StdSelect_BRepOwner) proprietaire =
            Handle(StdSelect_BRepOwner)::DownCast(m_contexte->SelectedOwner());
        if (proprietaire.IsNull() || !proprietaire->HasShape())
            continue;

        Handle(AIS_InteractiveObject) objet =
            Handle(AIS_InteractiveObject)::DownCast(proprietaire->Selectable());

        ElementSelectionne element;
        element.idPiece     = idPieceDe(objet);
        element.forme       = proprietaire->Shape();
        element.description = decrire(element.forme);
        resultat.push_back(element);
    }
    return resultat;
}

void ViewerWidget::selectionnerPiece(int idPiece)
{
    m_contexte->ClearSelected(false);
    for (const ObjetAffiche& affiche : m_objets)
    {
        if (affiche.idPiece == idPiece)
        {
            m_contexte->SetSelected(affiche.objet, false);
            break;
        }
    }
    m_contexte->UpdateCurrentViewer();
}

// Grille adaptative : selon le zoom, ajoute les graduations au mm puis les lignes au 0,1 mm,
// seulement dans la zone visible (le nombre de segments reste petit).
void ViewerWidget::ajusterGrilleFine()
{
    if (m_vue.IsNull() || !m_fenetreAttachee || m_grille.IsNull() || !m_contexte->IsDisplayed(m_grille))
        return;

    Standard_Integer largeur = 0, hauteur = 0;
    m_vue->Window()->Size(largeur, hauteur);
    if (largeur <= 0 || hauteur <= 0)
        return;

    int niveau = 0, cx = 0, cy = 0, demi = 0;
    const double mmParPixel = m_vue->Convert(1);
    // 1 mm fait au moins 30 px -> graduations au mm ; au moins 100 px -> lignes au 0,1 mm
    // (donc des lignes au 0,1 mm espacées d'au moins 10 px, bien lisibles).
    // Hystérésis : on change de niveau avec une marge, pour éviter le clignotement
    // quand le zoom reste autour d'un seuil.
    const int niveauActuel = m_grille->niveauDetail();
    const double seuilMm = (niveauActuel >= 1) ? 1.0 / 25.0 : 1.0 / 30.0;
    const double seuilDixiemes = (niveauActuel >= 2) ? 1.0 / 80.0 : 1.0 / 100.0;
    if (mmParPixel > 0.0 && mmParPixel <= seuilMm)
        niveau = (mmParPixel <= seuilDixiemes) ? 2 : 1;

    if (niveau > 0)
    {
        // Les 4 coins de la vue projetés sur le plan Z = 0 : fenêtre exacte même en vue inclinée
        const Standard_Integer coins[4][2] = {{0, 0}, {largeur, 0}, {0, hauteur}, {largeur, hauteur}};
        double xMin = 1e30, xMax = -1e30, yMin = 1e30, yMax = -1e30;
        bool ok = true;
        for (const auto& coin : coins)
        {
            Standard_Real x, y, z, vx, vy, vz;
            m_vue->ConvertWithProj(coin[0], coin[1], x, y, z, vx, vy, vz);
            if (std::abs(vz) < 0.05)
            {
                ok = false;
                break;
            }
            const double t = -z / vz;
            const double px = x + t * vx, py = y + t * vy;
            xMin = std::min(xMin, px);
            xMax = std::max(xMax, px);
            yMin = std::min(yMin, py);
            yMax = std::max(yMax, py);
        }
        if (ok)
        {
            // Fenêtre actuelle encore valable ? (zone visible incluse, et pas démesurée)
            // -> on ne recalcule rien : plus de reconstruction à chaque cran de molette.
            const int ancienCx = m_grille->centreX(), ancienCy = m_grille->centreY();
            const int ancienDemi = m_grille->demiFenetre();
            const double rayonVisible = std::max({xMax - xMin, yMax - yMin}) / 2.0;
            if (niveauActuel >= 1 && ancienDemi > 0 && xMin >= ancienCx - ancienDemi
                && xMax <= ancienCx + ancienDemi && yMin >= ancienCy - ancienDemi
                && yMax <= ancienCy + ancienDemi && ancienDemi <= 4.0 * std::max(rayonVisible, 5.0))
            {
                cx = ancienCx;
                cy = ancienCy;
                demi = ancienDemi;
            }
            else
            {
                cx = static_cast<int>(std::lround((xMin + xMax) / 20.0)) * 10; // pas de 10 mm
                cy = static_cast<int>(std::lround((yMin + yMax) / 20.0)) * 10;
                const double rayon = std::max({std::abs(xMin - cx), std::abs(xMax - cx),
                                               std::abs(yMin - cy), std::abs(yMax - cy)});
                // Tailles de fenêtre en paliers (10, 20, 40, 80 mm) avec 50 % de marge
                demi = 10;
                while (demi < 80 && demi < rayon * 1.5)
                    demi *= 2;
            }
        }
        else
            niveau = 0;
    }

    if (m_grille->definirDetail(niveau, cx, cy, demi))
        m_contexte->Redisplay(m_grille, false, true);
}

// Rattache la vue OpenCascade à la fenêtre native du widget. Appelé à l'affichage, quand la
// fenêtre native existe et se trouve à sa place dans la fenêtre principale, et de nouveau si Qt
// en change (QEvent::WinIdChange).
void ViewerWidget::attacherFenetre()
{
    if (m_vue.IsNull())
        return;

#ifdef _WIN32
    Handle(WNT_Window) fenetre = new WNT_Window(reinterpret_cast<Aspect_Handle>(winId()));
#else
    Handle(Aspect_DisplayConnection) connexion = m_viewer->Driver()->GetDisplayConnection();
    Handle(Xw_Window) fenetre = new Xw_Window(connexion, static_cast<Aspect_Drawable>(winId()));
#endif
    m_vue->SetWindow(fenetre);
#ifdef _WIN32
    if (!fenetre->IsMapped())
        fenetre->Map();
#endif
    // Sous Linux, pas de Map() explicite : c'est Qt qui affiche la fenêtre native. L'afficher
    // soi-même la rendait indépendante de la fenêtre principale dans certains environnements.

    // Fond en dégradé sombre, lissage des arêtes
    m_vue->SetBackgroundColor(Quantity_Color(0.10, 0.12, 0.15, Quantity_TOC_RGB));
    m_vue->SetBgGradientColors(Quantity_Color(0.20, 0.24, 0.30, Quantity_TOC_RGB),
                               Quantity_Color(0.07, 0.08, 0.10, Quantity_TOC_RGB),
                               Aspect_GFM_VER, false);
    m_vue->ChangeRenderingParams().IsAntialiasingEnabled = true;
#ifdef Q_OS_WIN
    m_vue->ChangeRenderingParams().NbMsaaSamples = 2; // plus léger sur les cartes graphiques intégrées
#else
    m_vue->ChangeRenderingParams().NbMsaaSamples = 4;
#endif
    m_vue->TriedronDisplay(Aspect_TOTP_LEFT_LOWER, Quantity_NOC_WHITE, 0.08, V3d_ZBUFFER);
    m_vue->SetProj(V3d_XposYnegZpos);
    m_vue->MustBeResized();
    m_fenetreAttachee = true;
}

// La zone 3D est une fenêtre native (X11/Windows). Dans certains environnements (machine
// virtuelle, gestionnaire de fenêtres sans composition...), sa position n'est pas toujours mise
// à jour quand la mise en page change : elle déborde alors sur les barres d'outils.
// On la recale donc explicitement sur l'emplacement du widget.
void ViewerWidget::synchroniserFenetreNative()
{
#ifdef _WIN32
    return; // inutile sous Windows (et source de redimensionnements parasites)
#endif
    QWindow* fenetre = windowHandle();
    if (!fenetre || !isVisible())
        return;
    QWidget* parentNatif = nativeParentWidget();
    if (!parentNatif)
        parentNatif = window();
    const QRect voulu(mapTo(parentNatif, QPoint(0, 0)), size());
    if (fenetre->geometry() != voulu)
        fenetre->setGeometry(voulu);
}

void ViewerWidget::moveEvent(QMoveEvent*)
{
    synchroniserFenetreNative();
}

void ViewerWidget::ajusterVue()
{
    if (m_vue.IsNull() || !m_fenetreAttachee)
        return;

    synchroniserFenetreNative();

    m_vue->Window()->DoResize();
    m_vue->MustBeResized();
    m_vue->Invalidate();
    m_vue->Redraw();
}

// ---------------------------------------------------------------------------
// Géométrie sous le curseur
// ---------------------------------------------------------------------------

bool ViewerWidget::rayonSousCurseur(const QPoint& ecran, gp_Pnt& origine, gp_Vec& direction) const
{
    Standard_Real x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0;
    m_vue->ConvertWithProj(ecran.x(), ecran.y(), x, y, z, vx, vy, vz);

    origine   = gp_Pnt(x, y, z);
    direction = gp_Vec(vx, vy, vz);
    if (direction.Magnitude() < 1e-9)
        return false;

    direction.Normalize();
    return true;
}

bool ViewerWidget::pointSurPlanSol(const QPoint& ecran, gp_Pnt& point) const
{
    gp_Pnt origine;
    gp_Vec direction;
    if (!rayonSousCurseur(ecran, origine, direction))
        return false;

    // Plan du sol vu presque de profil : le déplacement n'aurait pas de sens.
    if (std::abs(direction.Z()) < 0.05)
        return false;

    const double t = -origine.Z() / direction.Z();
    point = gp_Pnt(origine.X() + t * direction.X(),
                   origine.Y() + t * direction.Y(),
                   0.0);
    return true;
}

bool ViewerWidget::parametreSurDroite(const QPoint& ecran, const gp_Pnt& point,
                                      const gp_Vec& normale, double& s) const
{
    gp_Pnt origine;
    gp_Vec direction;
    if (!rayonSousCurseur(ecran, origine, direction))
        return false;

    // Points les plus proches de deux droites : P(s) = point + s * normale
    // (normale de longueur 1) et Q(t) = origine + t * direction.
    const gp_Vec w0(origine, point);
    const double b = normale.Dot(direction);
    const double denominateur = 1.0 - b * b;
    if (denominateur < 1e-6)
        return false; // droite alignée avec la ligne de visée

    const double d = normale.Dot(w0);
    const double e = direction.Dot(w0);
    s = (b * e - d) / denominateur;
    return true;
}

double ViewerWidget::aimanter(double valeur) const
{
    if (m_pasAimantation <= 0.0)
        return valeur;
    return std::round(valeur / m_pasAimantation) * m_pasAimantation;
}

// ---------------------------------------------------------------------------
// Gestes : déplacement d'une pièce, étirement d'une face
// ---------------------------------------------------------------------------

bool ViewerWidget::rassemblerSelection(Bnd_Box& boite)
{
    m_idsDeplaces.clear();
    m_objetsDeplaces.clear();
    m_centresDeplaces.clear();

    for (const ElementSelectionne& element : selection())
    {
        if (m_idsDeplaces.contains(element.idPiece))
            continue;

        for (const ObjetAffiche& affiche : m_objets)
        {
            if (affiche.idPiece != element.idPiece)
                continue;

            const Bnd_Box& boiteObjet = affiche.objet->BoundingBox();
            if (boiteObjet.IsVoid())
                continue;

            double xmin = 0, ymin = 0, zmin = 0, xmax = 0, ymax = 0, zmax = 0;
            boiteObjet.Get(xmin, ymin, zmin, xmax, ymax, zmax);

            m_objetsDeplaces.push_back(affiche.objet);
            m_centresDeplaces.push_back(
                gp_Pnt((xmin + xmax) / 2.0, (ymin + ymax) / 2.0, (zmin + zmax) / 2.0));
            boite.Add(boiteObjet);
        }
        m_idsDeplaces.append(element.idPiece);
    }
    return !m_objetsDeplaces.empty() && !boite.IsVoid();
}

bool ViewerWidget::preparerDeplacement()
{
    if (!pointSurPlanSol(m_positionPression, m_pointDepart))
        return false;

    Bnd_Box boite;
    if (!rassemblerSelection(boite))
        return false;

    // Le coin le plus bas-gauche de la boîte englobante sert de repère d'aimantation.
    double zmin = 0, xmax = 0, ymax = 0, zmax = 0;
    boite.Get(m_coinX, m_coinY, zmin, xmax, ymax, zmax);
    m_dx = 0.0;
    m_dy = 0.0;
    return true;
}

void ViewerWidget::mettreAJourDeplacement(const QPoint& ecran)
{
    gp_Pnt courant;
    if (!pointSurPlanSol(ecran, courant))
        return;

    // On aimante la position finale du coin de référence, pas le déplacement brut :
    // la pièce se pose ainsi exactement sur la grille.
    const double cibleX = aimanter(m_coinX + courant.X() - m_pointDepart.X());
    const double cibleY = aimanter(m_coinY + courant.Y() - m_pointDepart.Y());
    m_dx = cibleX - m_coinX;
    m_dy = cibleY - m_coinY;

    gp_Trsf translation;
    translation.SetTranslation(gp_Vec(m_dx, m_dy, 0.0));
    for (const Handle(AIS_Shape)& objet : m_objetsDeplaces)
        objet->SetLocalTransformation(translation);
    suivreMesureRigide();
    m_contexte->UpdateCurrentViewer();

    auto n = [](double v) { return QString::number(v == 0.0 ? 0.0 : v, 'f', 2); };
    annoncerGeste(tr("Position : X = %1 mm, Y = %2 mm\nDéplacement : ΔX = %3, ΔY = %4 mm")
                      .arg(n(cibleX), n(cibleY), n(m_dx), n(m_dy)));
}

ViewerWidget::~ViewerWidget()
{
    arreterCalculEtirement();
}

bool ViewerWidget::preparerOrientation()
{
    Bnd_Box boite;
    if (!rassemblerSelection(boite))
        return false;

    m_angle = 0.0;
    return true;
}

double ViewerWidget::aimanterAngle(double degres) const
{
    if (m_pasAngle <= 0.0)
        return degres;
    return std::round(degres / m_pasAngle) * m_pasAngle;
}

void ViewerWidget::mettreAJourOrientation(const QPoint& ecran)
{
    // 0,5° par pixel parcouru horizontalement ; vers la droite = angle positif
    // (règle de la main droite autour de l'axe choisi).
    m_angle = aimanterAngle((ecran.x() - m_positionPression.x()) * 0.5);

    QString nomAxe = QStringLiteral("Z");
    gp_Dir direction(0.0, 0.0, 1.0);
    if (m_axe == AxeRotation::X)
    {
        nomAxe = QStringLiteral("X");
        direction = gp_Dir(1.0, 0.0, 0.0);
    }
    else if (m_axe == AxeRotation::Y)
    {
        nomAxe = QStringLiteral("Y");
        direction = gp_Dir(0.0, 1.0, 0.0);
    }

    constexpr double pi = 3.14159265358979323846;
    for (std::size_t i = 0; i < m_objetsDeplaces.size(); ++i)
    {
        // Chaque pièce tourne autour de son propre centre.
        gp_Trsf rotation;
        rotation.SetRotation(gp_Ax1(m_centresDeplaces[i], direction), m_angle * pi / 180.0);
        m_objetsDeplaces[i]->SetLocalTransformation(rotation);
    }
    suivreMesureRigide();
    m_contexte->UpdateCurrentViewer();

    annoncerGeste(tr("Rotation autour de %1 : %2°")
                      .arg(nomAxe, QString::number(m_angle, 'f', 1)));
}

void ViewerWidget::annoncerGeste(const QString& texte)
{
    QString pourBarre = texte;
    pourBarre.replace('\n', QStringLiteral("   |   "));
    emit messageApercu(pourBarre);
    emit apercuGeste(texte);
}

void ViewerWidget::terminerGeste()
{
    emit apercuGeste(QString()); // masque l'affichage près du curseur
    const Geste geste = m_geste;
    m_geste = Geste::Aucun;
    m_gesteDemarre = false;

    if (geste == Geste::Deplacement)
    {
        for (const Handle(AIS_Shape)& objet : m_objetsDeplaces)
            objet->ResetTransformation();
        m_contexte->UpdateCurrentViewer();
        m_objetsDeplaces.clear();

        if (m_dx != 0.0 || m_dy != 0.0)
            emit deplacementTermine(m_idsDeplaces, m_dx, m_dy);
    }
    else if (geste == Geste::Orientation)
    {
        for (const Handle(AIS_Shape)& objet : m_objetsDeplaces)
            objet->ResetTransformation();
        m_contexte->UpdateCurrentViewer();
        m_objetsDeplaces.clear();

        if (m_angle != 0.0)
        {
            const double rx = (m_axe == AxeRotation::X) ? m_angle : 0.0;
            const double ry = (m_axe == AxeRotation::Y) ? m_angle : 0.0;
            const double rz = (m_axe == AxeRotation::Z) ? m_angle : 0.0;
            emit rotationTerminee(m_idsDeplaces, rx, ry, rz);
        }
    }
    else if (geste == Geste::Etirement)
    {
        emit apercuGeste(QString());
        // Si le dernier calcul n'est pas fini (ou pas à jour), on l'attend : la fenêtre reste
        // utilisable, et la pièce est validée dès que le résultat arrive.
        // Le résultat définitif (avec fusion des faces coplanaires et vérification) se calcule
        // maintenant, une seule fois ; pendant le geste, seul l'aperçu rapide était calculé.
        m_terminaisonDifferee = true;
        // Cette valeur a déjà été essayée et abandonnée (trop long ou impossible) : inutile de
        // recommencer, on garde la pièce telle qu'elle était.
        if (!m_calculEtirementEnCours && m_calculInterrompu && m_distanceCalculee == m_distance)
        {
            finaliserEtirement();
            return;
        }
        if (m_minuterieEtirement)
            m_minuterieEtirement->stop();
        if (m_minuterieDessin)
            m_minuterieDessin->stop();
        m_dessinEnAttente = false;
        emit messageApercu(tr("Calcul de l'étirement en cours…"));
        if (!m_calculEtirementEnCours)
            lancerCalculEtirement();
        return;
    }
}

void ViewerWidget::afficherBulle(const QString& texte)
{
    if (!m_bulle)
    {
        // Fenêtre indépendante (la vue OpenGL ne peut pas porter de widget enfant).
        m_bulle = new QLabel(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowTransparentForInput
                                          | Qt::WindowDoesNotAcceptFocus);
        m_bulle->setAttribute(Qt::WA_ShowWithoutActivating);
        m_bulle->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_bulle->setTextFormat(Qt::PlainText);
        m_bulle->setStyleSheet(QStringLiteral(
            "QLabel { background-color: rgba(30, 36, 48, 225); color: #ffffff; border: 1px solid #f2c200;"
            " border-radius: 4px; padding: 3px 7px; }"));
    }
    m_bulle->setText(texte);
    m_bulle->adjustSize();
    m_bulle->move(QCursor::pos() + QPoint(18, 22));
    if (!m_bulle->isVisible())
        m_bulle->show();
}

void ViewerWidget::masquerBulle()
{
    if (m_bulle)
        m_bulle->hide();
}

void ViewerWidget::leaveEvent(QEvent*)
{
    if (m_minuterieSurvol)
        m_minuterieSurvol->stop();
    masquerBulle();
    m_dernierSurvol.Nullify();
}

void ViewerWidget::paintEvent(QPaintEvent*)
{
    if (!m_fenetreAttachee)
        return;
    synchroniserFenetreNative();
    ajusterGrilleFine(); // la vue a pu changer autrement qu'à la souris (cadrage, saisie de valeur...)
    m_vue->Redraw();
}

QPoint ViewerWidget::versPixels(const QPointF& logique) const
{
    // OpenCascade travaille en pixels réels de la fenêtre ; Qt donne des coordonnées
    // logiques. Les deux diffèrent dès que l'affichage Windows est à 125 %, 150 %...
    const qreal f = devicePixelRatioF();
    return QPoint(qRound(logique.x() * f), qRound(logique.y() * f));
}

QRect ViewerWidget::zoneMesureEcran() const
{
    if (m_ancragesMesure.size() < 2 || m_mesurePerdueGeste || m_vue.IsNull())
        return QRect();

    const qreal f = devicePixelRatioF();
    auto versLocal = [this, f](const gp_Pnt& p) {
        Standard_Integer px = 0, py = 0;
        m_vue->Convert(p.X(), p.Y(), p.Z(), px, py);
        return QPoint(qRound(px / f), qRound(py / f));
    };
    const QPoint a = versLocal(m_ancragesMesure[0].position);
    const QPoint b = versLocal(m_ancragesMesure[1].position);
    const QPoint milieu = (a + b) / 2;

    // Le trait et ses deux repères, plus la valeur : écrite près du milieu, un peu au-dessus
    QRect zone = QRect(a, b).normalized();
    zone = zone.united(QRect(milieu.x() - 120, milieu.y() - 60, 240, 80));
    zone.adjust(-10, -10, 10, 10);
    return QRect(mapToGlobal(zone.topLeft()), zone.size());
}

void ViewerWidget::resizeEvent(QResizeEvent*)
{
    ajusterVue();
}

void ViewerWidget::showEvent(QShowEvent*)
{
    if (!m_fenetreAttachee)
        attacherFenetre();
    ajusterVue();
    // Une fois la mise en page terminée, on resynchronise une dernière fois
    // (et on cadre la vue au tout premier affichage).
    QTimer::singleShot(0, this, [this]() {
        ajusterVue();
        // Seconde passe un peu plus tard : certains gestionnaires de fenêtres finissent la mise en page après
        QTimer::singleShot(300, this, [this]() { ajusterVue(); });
        if (m_premierAffichage)
        {
            m_premierAffichage = false;
            recadrer();
        }
    });
}

void ViewerWidget::mousePressEvent(QMouseEvent* evenement)
{
    if (m_terminaisonDifferee)
        return; // un étirement est en train d'être validé
    m_ignorerRelache = false;
    if (m_minuterieSurvol)
        m_minuterieSurvol->stop();
    m_dernierSurvol.Nullify();
    m_dernierePosition = versPixels(evenement->position());
    m_positionPression = m_dernierePosition;
    m_gesteDemarre = false;
    m_geste = Geste::Aucun;

    if (evenement->button() != Qt::LeftButton)
        return;

    m_geste = Geste::Rotation; // par défaut : on fait tourner la vue

    // Appui sur un élément DÉJÀ sélectionné : on le déplace (pièce) ou on l'étire (face plane).
    if (!m_esquisseActive && !evenement->modifiers().testFlag(Qt::ShiftModifier))
    {
        const Handle(SelectMgr_EntityOwner) cible = pointerCurseur(m_dernierePosition, true, false);
        if (!cible.IsNull())
        {
            const Handle(SelectMgr_EntityOwner) proprietaire = cible;
            if (!proprietaire.IsNull() && m_contexte->IsSelected(proprietaire))
            {
                if (m_mode == ModeSelection::Piece && m_outilRotation && preparerOrientation())
                    m_geste = Geste::Orientation;
                else if (m_mode == ModeSelection::Piece && !m_outilRotation && preparerDeplacement())
                    m_geste = Geste::Deplacement;
                else if (m_mode == ModeSelection::Face && preparerEtirement(proprietaire))
                    m_geste = Geste::Etirement;
            }
        }
    }

    if (m_geste == Geste::Rotation)
        m_vue->StartRotation(m_dernierePosition.x(), m_dernierePosition.y());
}

void ViewerWidget::mouseMoveEvent(QMouseEvent* evenement)
{
    const QPoint position = versPixels(evenement->position());

    if (evenement->buttons() & Qt::LeftButton)
    {
        if (m_geste == Geste::Rotation)
        {
            m_vue->Rotation(position.x(), position.y());
            ajusterGrilleFine();
        }
        else if (m_geste == Geste::Deplacement || m_geste == Geste::Orientation
                 || m_geste == Geste::Etirement)
        {
            if (!m_gesteDemarre)
            {
                // On attend un vrai glissement : un simple clic reste une sélection.
                if ((position - m_positionPression).manhattanLength() <= 4)
                    return;
                m_gesteDemarre = true;
                memoriserPositionsMesure();

                if (m_geste == Geste::Etirement)
                {
                    // Pendant l'étirement, la face n'a plus à rester en surbrillance.
                    m_contexte->ClearSelected(true);
                    emit selectionChangee();
                }
            }

            if (m_geste == Geste::Deplacement)
                mettreAJourDeplacement(position);
            else if (m_geste == Geste::Orientation)
                mettreAJourOrientation(position);
            else
                mettreAJourEtirement(position);
        }
    }
    else if (evenement->buttons() & (Qt::RightButton | Qt::MiddleButton))
    {
        m_vue->Pan(position.x() - m_dernierePosition.x(),
                   m_dernierePosition.y() - position.y());
        m_dernierePosition = position;
        ajusterGrilleFine();
    }
    else
    {
        if (m_esquisseActive)
        {
            // Esquisse : aperçu du profil en cours de tracé
            gp_Pnt2d uv;
            if (pointSurEsquisse(position, uv))
            {
                gp_Pnt2d saisi;
                if (!m_saisie.isEmpty() && pointDepuisSaisie(saisi))
                {
                    m_dernierUV = uv;
                    m_typeAimant = 0;
                    mettreAJourApercu(saisi);
                }
                else
                {
                    if (m_outilEsquisse == OutilEsquisse::Polygone)
                        uv = aimanterPolygone(position, uv);
                    else
                        m_typeAimant = 0;
                    m_dernierUV = uv;
                    mettreAJourApercu(uv);
                }
            }
        }
        else
        {
            // Simple survol : mise en surbrillance de l'élément sous le curseur.
            // On ne redessine que si l'élément survolé change, pour éviter le scintillement.
            // La détection est limitée à ~20 fois par seconde : près du bord d'un perçage,
            // deux faces sont détectées à tour de rôle d'un pixel à l'autre, ce qui faisait
            // clignoter la surbrillance quand la souris bougeait.
            if (!m_mesureActive)
                masquerBulle();
            constexpr qint64 intervalleMs = 50;
            m_survolEnAttente = position;
            if (m_horlogeSurvol.isValid() && m_horlogeSurvol.elapsed() < intervalleMs)
            {
                if (!m_minuterieSurvol)
                {
                    m_minuterieSurvol = new QTimer(this);
                    m_minuterieSurvol->setSingleShot(true);
                    connect(m_minuterieSurvol, &QTimer::timeout, this, [this]() {
                        if (!m_esquisseActive && m_geste == Geste::Aucun)
                            appliquerSurvol(m_survolEnAttente);
                    });
                }
                if (!m_minuterieSurvol->isActive())
                    m_minuterieSurvol->start(static_cast<int>(intervalleMs - m_horlogeSurvol.elapsed()) + 1);
                return;
            }
            appliquerSurvol(position);
        }
    }
}

double ViewerWidget::tailleProprietaire(const Handle(SelectMgr_EntityOwner)& proprietaire) const
{
    if (proprietaire.IsNull())
        return 1e100;
    const Handle(SelectMgr_SelectableObject) objet = proprietaire->Selectable();
    if (objet.IsNull())
        return 1e100;
    Bnd_Box boite;
    objet->BoundingBox(boite);
    if (boite.IsVoid() || boite.IsOpen())
        return 1e100;
    return std::sqrt(boite.SquareExtent()); // diagonale de la boîte englobante de la pièce
}

Handle(SelectMgr_EntityOwner) ViewerWidget::pointerCurseur(const QPoint& position, bool preferSelection, bool cycler)
{
    m_detectionSurchargee = false;
    m_contexte->MoveTo(position.x(), position.y(), m_vue, false);
    if (!m_contexte->HasDetected())
        return Handle(SelectMgr_EntityOwner)();

    const Handle(SelectMgr_EntityOwner) actuel = m_contexte->DetectedOwner();
    if (actuel.IsNull())
        return actuel;

    const auto&         selecteur = m_contexte->MainSelector();
    const Standard_Integer nb     = selecteur->NbPicked();
    if (nb < 2)
        return actuel;

    // Critère de profondeur de l'élément retenu par OpenCascade
    Standard_Integer rangActuel = 0;
    for (Standard_Integer i = 1; i <= nb; ++i)
    {
        if (selecteur->Picked(i).get() == actuel.get())
        {
            rangActuel = i;
            break;
        }
    }
    if (rangActuel == 0)
        return actuel;
    const SelectMgr_SortCriterion reference = selecteur->PickedData(rangActuel);

    // Pendant une mesure, sommets, arêtes et faces sont actifs ensemble : on ne compare que des
    // éléments de même nature (le sommet l'emporte sur la face, comme avant).
    auto nature = [this](const Handle(SelectMgr_EntityOwner)& o) {
        if (!m_mesureActive)
            return static_cast<int>(-1);
        const Handle(StdSelect_BRepOwner) brep = Handle(StdSelect_BRepOwner)::DownCast(o);
        return (!brep.IsNull() && brep->HasShape()) ? static_cast<int>(brep->Shape().ShapeType()) : -2;
    };
    const int natureActuel = nature(actuel);

    // Candidats à égalité de profondeur (dans la tolérance de sélection), de la plus petite pièce
    // à la plus grande.
    struct Candidat
    {
        Handle(SelectMgr_EntityOwner) proprietaire;
        double                        taille = 0.0;
    };
    std::vector<Candidat> egalite;
    for (Standard_Integer i = 1; i <= nb; ++i)
    {
        const SelectMgr_SortCriterion& critere = selecteur->PickedData(i);
        if (critere.ZLayerPosition != reference.ZLayerPosition)
            continue;
        // « À fleur » = écart de profondeur d'au plus ~0,1 mm, quel que soit le zoom. Plus large que
        // le strict égal : des pièces importées (STEP) affleurent souvent à quelques centièmes de mm
        // près. Plus étroit que la tolérance d'OpenCascade, qui peut atteindre plusieurs millimètres
        // et ferait désigner une pièce cachée sous la surface.
        const double ecartMax = 0.1 + 1e-4 * std::abs(reference.Depth);
        if (std::abs(critere.Depth - reference.Depth) > ecartMax)
            continue;
        const Handle(SelectMgr_EntityOwner) proprietaire = selecteur->Picked(i);
        if (proprietaire.IsNull() || nature(proprietaire) != natureActuel)
            continue;
        egalite.push_back({proprietaire, tailleProprietaire(proprietaire)});
    }
    if (egalite.size() < 2)
        return actuel;

    // Tri stable : à taille égale (éléments d'une même pièce), l'ordre d'OpenCascade est conservé.
    std::stable_sort(egalite.begin(), egalite.end(),
                     [](const Candidat& a, const Candidat& b) { return a.taille < b.taille - 1e-9; });

    // Si toutes les candidates appartiennent à la même pièce, rien à arbitrer.
    if (egalite.back().taille - egalite.front().taille <= 1e-9)
        return actuel;

    Handle(SelectMgr_EntityOwner) choisi = egalite.front().proprietaire;

    std::size_t selectionnee = egalite.size();
    for (std::size_t i = 0; i < egalite.size(); ++i)
    {
        if (m_contexte->IsSelected(egalite[i].proprietaire))
        {
            selectionnee = i;
            break;
        }
    }
    if (selectionnee < egalite.size())
    {
        if (preferSelection)
            choisi = egalite[selectionnee].proprietaire;                          // on déplace celle-là
        else if (cycler)
        {
            // La pièce suivante (de taille différente, donc pas un autre élément de la même pièce)
            for (std::size_t k = 1; k < egalite.size(); ++k)
            {
                const Candidat& autre = egalite[(selectionnee + k) % egalite.size()];
                if (std::abs(autre.taille - egalite[selectionnee].taille) > 1e-9)
                {
                    choisi = autre.proprietaire;
                    break;
                }
            }
        }
    }

    if (choisi.get() == actuel.get())
        return actuel;

    // On amène la désignation sur l'élément choisi (parcours des éléments détectés au même endroit).
    for (Standard_Integer i = 0; i < nb && m_contexte->DetectedOwner().get() != choisi.get(); ++i)
        m_contexte->HilightNextDetected(m_vue, false);
    m_detectionSurchargee = true;
    return choisi;
}

void ViewerWidget::appliquerSurvol(const QPoint& position)
{
    m_horlogeSurvol.restart();
    pointerCurseur(position);
    Handle(SelectMgr_EntityOwner) survole;
    if (m_contexte->HasDetected())
        survole = m_contexte->DetectedOwner();
    if (survole.get() != m_dernierSurvol.get())
    {
        m_dernierSurvol = survole;
        m_contexte->UpdateCurrentViewer();
    }
    if (m_mesureActive)
        mettreAJourApercuMesure(position);
}

void ViewerWidget::mouseReleaseEvent(QMouseEvent* evenement)
{
    if (evenement->button() != Qt::LeftButton)
        return;

    // Relâchement qui suit le double-clic sur une cote : pas de nouveau point
    if (m_ignorerRelache)
    {
        m_ignorerRelache = false;
        m_geste          = Geste::Aucun;
        return;
    }

    // Fin d'un déplacement ou d'un étirement
    if (m_gesteDemarre)
    {
        terminerGeste();
        return;
    }

    m_geste = Geste::Aucun;

    const QPoint position = versPixels(evenement->position());

    // Un glissement est une rotation, pas une sélection.
    if ((position - m_positionPression).manhattanLength() > 4)
        return;

    // En esquisse, un clic place un point au lieu de sélectionner.
    if (m_esquisseActive)
    {
        placerPointEsquisse(position);
        return;
    }

    // Outil de mesure : un clic choisit un point à mesurer.
    if (m_mesureActive)
    {
        ajouterPointMesure(position);
        return;
    }

    const AIS_SelectionScheme schema = evenement->modifiers().testFlag(Qt::ShiftModifier)
                                           ? AIS_SelectionScheme_XOR
                                           : AIS_SelectionScheme_Replace;

    const Handle(SelectMgr_EntityOwner) cible = pointerCurseur(position, false, schema == AIS_SelectionScheme_Replace);
    bool fait = false;
    if (!cible.IsNull() && m_detectionSurchargee)
    {
        // Élément choisi par nos soins parmi des faces à fleur : on le sélectionne directement.
        try
        {
            if (schema == AIS_SelectionScheme_XOR)
                m_contexte->AddOrRemoveSelected(cible, false);
            else
                m_contexte->SetSelected(cible, false);
            fait = m_contexte->NbSelected() > 0 || schema == AIS_SelectionScheme_XOR;
        }
        catch (const Standard_Failure&)
        {
            fait = false;
        }
    }
    if (!fait)
    {
        // Cas ordinaire, ou si la sélection directe n'a rien donné : sélection d'OpenCascade,
        // comme avant (on refait la désignation pour repartir d'un état sain).
        m_contexte->MoveTo(position.x(), position.y(), m_vue, false);
        m_contexte->SelectDetected(schema);
    }
    m_contexte->UpdateCurrentViewer(); // redessine pour afficher la couleur de sélection
    m_dernierSurvol.Nullify();
    emit selectionChangee();
}

void ViewerWidget::wheelEvent(QWheelEvent* evenement)
{
    const QPoint position = versPixels(evenement->position());

    // Souris : angleDelta (120 par cran). Pavé tactile : valeurs plus petites, ou seulement
    // pixelDelta selon le système.
    int delta = evenement->angleDelta().y();
    if (delta == 0)
        delta = evenement->pixelDelta().y() * 2;
    if (delta == 0)
        delta = evenement->angleDelta().x();
    if (delta == 0)
        return;

    // Zoom centré sur le curseur ; si la vue n'a pas bougé, on applique directement
    // un changement d'échelle (proportionnel à la valeur reçue, donc doux au pavé tactile).
    const double avant = m_vue->Scale();
    m_vue->StartZoomAtPoint(position.x(), position.y());
    m_vue->ZoomAtPoint(0, 0, delta, 0);
    if (std::abs(m_vue->Scale() - avant) <= 1e-9 * std::abs(avant))
        m_vue->SetScale(avant * std::pow(1.0015, delta));
    ajusterGrilleFine();
    m_vue->Redraw();
    evenement->accept();
}

// ---------------------------------------------------------------------------
// Esquisse 2D
// ---------------------------------------------------------------------------

bool ViewerWidget::event(QEvent* evenement)
{
    // Pendant un tracé, les chiffres et quelques lettres servent à saisir des cotes : on les
    // empêche de déclencher les raccourcis de la fenêtre (vues 1-4, X = extruder...).
    if (evenement->type() == QEvent::ShortcutOverride && m_esquisseActive && !m_pointsEnCours.empty())
    {
        auto* touche = static_cast<QKeyEvent*>(evenement);
        const QString t = touche->text();
        const bool saisie = (!t.isEmpty() && QStringLiteral("0123456789.,xXdD ;").contains(t[0]))
                            || touche->key() == Qt::Key_Backspace
                            || touche->key() == Qt::Key_Return || touche->key() == Qt::Key_Enter
                            || touche->key() == Qt::Key_Escape;
        if (saisie && touche->modifiers() == Qt::NoModifier)
        {
            evenement->accept();
            return true;
        }
    }
    // Qt a changé l'identifiant de la fenêtre native (réparentage...) : on rattache la vue à la nouvelle
    #ifndef _WIN32
    if (evenement->type() == QEvent::WinIdChange && m_fenetreAttachee)
    {
        const bool resultat = QWidget::event(evenement);
        attacherFenetre();
        ajusterVue();
        return resultat;
    }
#endif
    return QWidget::event(evenement);
}

// ---------------------------------------------------------------------------
// Mesure de distance entre deux points
// ---------------------------------------------------------------------------

void ViewerWidget::keyPressEvent(QKeyEvent* evenement)
{
    if (m_mesureActive && evenement->key() == Qt::Key_Escape)
    {
        if (!m_ancragesMesure.empty())
        {
            effacerMesure();
            masquerBulle();
            m_contexte->UpdateCurrentViewer();
            emit messageApercu(tr("Mesure : cliquez sur un premier point. Échap pour quitter l'outil."));
        }
        else
        {
            arreterMesure();
        }
        return;
    }
    if (!m_mesureActive && !m_esquisseActive && evenement->key() == Qt::Key_Escape
        && (!m_paroisFines.IsNull() || !m_ancragesMesure.empty()))
    {
        effacerParoisFines();
        effacerMesure();
        m_contexte->UpdateCurrentViewer();
        return;
    }
    if (m_esquisseActive)
    {
        const QString t = evenement->text();

        if (!m_pointsEnCours.empty() && evenement->modifiers() == Qt::NoModifier)
        {
            if (!t.isEmpty() && QStringLiteral("0123456789.,xXdD ;").contains(t[0]))
            {
                m_saisie += t;
                rafraichirApercuSaisie();
                return;
            }
            if (evenement->key() == Qt::Key_Backspace && !m_saisie.isEmpty())
            {
                m_saisie.chop(1);
                rafraichirApercuSaisie();
                return;
            }
        }

        if (evenement->key() == Qt::Key_Return || evenement->key() == Qt::Key_Enter)
        {
            gp_Pnt2d saisi;
            if (!m_saisie.isEmpty() && pointDepuisSaisie(saisi))
                validerPointEsquisse(saisi);
            else
                fermerPolygone();
            return;
        }
        if (evenement->key() == Qt::Key_Escape)
        {
            if (!m_saisie.isEmpty())
            {
                m_saisie.clear();
                effacerApercu();
                m_contexte->UpdateCurrentViewer();
                return;
            }
            m_pointsEnCours.clear();
            effacerApercu();
            m_contexte->UpdateCurrentViewer();
            return;
        }
    }
    QWidget::keyPressEvent(evenement);
}
