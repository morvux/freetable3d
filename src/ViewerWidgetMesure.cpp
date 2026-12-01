// Mesure : accroches, points, segment et suivi des ancrages pendant les déplacements.
// (Partie de ViewerWidget : voir ViewerWidget.cpp pour le reste de la classe.)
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


void ViewerWidget::activerModesMesure()
{
    // Sommets, arêtes et faces sont tous sélectionnables : les sommets (prioritaires) donnent
    // un point exact, arêtes et faces donnent le point sous le curseur.
    for (const ObjetAffiche& affiche : m_objets)
    {
        m_contexte->Deactivate(affiche.objet);
        m_contexte->Activate(affiche.objet, AIS_Shape::SelectionMode(TopAbs_VERTEX));
        m_contexte->Activate(affiche.objet, AIS_Shape::SelectionMode(TopAbs_EDGE));
        m_contexte->Activate(affiche.objet, AIS_Shape::SelectionMode(TopAbs_FACE));
    }
}

void ViewerWidget::afficherParoisFines(const std::vector<gp_Pnt>& points, double rayon)
{
    effacerParoisFines();
    if (points.empty())
    {
        m_contexte->UpdateCurrentViewer();
        return;
    }

    BRep_Builder    constructeur;
    TopoDS_Compound reperes;
    constructeur.MakeCompound(reperes);
    for (const gp_Pnt& p : points)
        constructeur.Add(reperes, BRepPrimAPI_MakeSphere(p, std::max(rayon, 0.05)).Shape());

    m_paroisFines = new AIS_Shape(reperes);
    m_paroisFines->SetColor(Quantity_Color(0.95, 0.10, 0.10, Quantity_TOC_RGB));
    m_contexte->Display(m_paroisFines, AIS_Shaded, -1, false);
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::effacerParoisFines()
{
    if (m_paroisFines.IsNull())
        return;
    m_contexte->Remove(m_paroisFines, false);
    m_paroisFines.Nullify();
}

void ViewerWidget::definirOutilMesure(bool actif)
{
    if (actif == m_mesureActive)
        return;

    if (!actif)
    {
        arreterMesure();
        return;
    }

    if (m_esquisseActive)
        return; // pas de mesure pendant une esquisse

    m_contexte->ClearSelected(false);
    m_mesureActive = true;
    if (m_ancragesMesure.size() >= 2)
        effacerMesure(); // on repart d'une mesure vierge
    m_dernierSurvol.Nullify();
    m_contexte->SetPixelTolerance(5); // viser un sommet doit rester facile
    activerModesMesure();
    // Pendant la mesure, le survol n'est plus rempli mais seulement dessiné en contour :
    // une face pleine en surbrillance recouvrirait le trait de mesure posé sur elle.
    m_contexte->HighlightStyle(Prs3d_TypeOfHighlight_Dynamic)->SetDisplayMode(AIS_WireFrame);
    m_contexte->HighlightStyle(Prs3d_TypeOfHighlight_LocalDynamic)->SetDisplayMode(AIS_WireFrame);
    setCursor(Qt::CrossCursor);
    m_contexte->UpdateCurrentViewer();
    emit selectionChangee();
    emit messageApercu(tr("Mesure : cliquez sur un premier point (sommet, milieu d'arête, centre de face, "
                          "de cercle ou de pièce), puis sur un second. Échap pour effacer puis quitter."));
}

void ViewerWidget::arreterMesure()
{
    if (!m_mesureActive)
        return;
    m_mesureActive = false;
    // Une mesure terminée reste affichée et suit la pièce quand on la déplace ou l'étire ;
    // un premier point resté seul est abandonné.
    if (m_ancragesMesure.size() < 2)
        effacerMesure();
    retirerMarqueurAccroche();
    masquerBulle();
    unsetCursor();
    m_dernierSurvol.Nullify();
    m_contexte->SetPixelTolerance(m_mode == ModeSelection::Face ? 1 : 2);
    m_contexte->HighlightStyle(Prs3d_TypeOfHighlight_Dynamic)->SetDisplayMode(AIS_Shaded);
    m_contexte->HighlightStyle(Prs3d_TypeOfHighlight_LocalDynamic)->SetDisplayMode(AIS_Shaded);

    for (const ObjetAffiche& affiche : m_objets)
    {
        m_contexte->Deactivate(affiche.objet);
        m_contexte->Activate(affiche.objet, modeOcct());
    }
    m_contexte->ClearSelected(false);
    m_contexte->UpdateCurrentViewer();
    emit outilMesureArrete();
    emit selectionChangee();
}

void ViewerWidget::retirerSegmentMesure()
{
    if (!m_ligneMesure.IsNull())
    {
        m_contexte->Remove(m_ligneMesure, false);
        m_ligneMesure.Nullify();
    }
    if (!m_texteMesure.IsNull())
    {
        m_contexte->Remove(m_texteMesure, false);
        m_texteMesure.Nullify();
    }
}

void ViewerWidget::retirerMarqueurAccroche()
{
    if (!m_marqueurAccroche.IsNull())
    {
        m_contexte->Remove(m_marqueurAccroche, false);
        m_marqueurAccroche.Nullify();
    }
}

void ViewerWidget::effacerMesure()
{
    retirerSegmentMesure();
    retirerMarqueurAccroche();
    for (const Handle(AIS_Point)& marqueur : m_marqueursMesure)
        m_contexte->Remove(marqueur, false);
    m_marqueursMesure.clear();
    m_ancragesMesure.clear();
    m_formesMesure.clear();
    m_positionsAvantGeste.clear();
    m_ancragesAvantGeste.clear();
    m_mesurePerdueGeste = false;
}

QString ViewerWidget::nomAccroche(ancrage::Genre genre)
{
    switch (genre)
    {
    case ancrage::Genre::Sommet:       return QObject::tr("Sommet");
    case ancrage::Genre::MilieuArete:  return QObject::tr("Milieu d'arête");
    case ancrage::Genre::CentreCercle: return QObject::tr("Centre du cercle");
    case ancrage::Genre::CentreFace:   return QObject::tr("Centre de la face");
    case ancrage::Genre::CentrePiece:  return QObject::tr("Centre de la pièce");
    default:                           break;
    }
    return QString();
}

void ViewerWidget::afficherMarqueur(Handle(AIS_Point)& marqueur, const gp_Pnt& p, const Quantity_Color& couleur)
{
    if (!marqueur.IsNull())
        m_contexte->Remove(marqueur, false);
    marqueur = new AIS_Point(new Geom_CartesianPoint(p));
    marqueur->SetColor(couleur);
    m_contexte->Display(marqueur, 0, -1, false);
    m_contexte->SetZLayer(marqueur, Graphic3d_ZLayerId_Topmost);
}

bool ViewerWidget::pointMesure(gp_Pnt& point, bool& sommet) const
{
    sommet = false;
    if (!m_contexte->HasDetected())
        return false;

    const Handle(SelectMgr_EntityOwner) proprietaire = m_contexte->DetectedOwner();
    if (proprietaire.IsNull())
        return false;

    // Sommet : coordonnées exactes
    const Handle(StdSelect_BRepOwner) brep = Handle(StdSelect_BRepOwner)::DownCast(proprietaire);
    if (!brep.IsNull() && brep->HasShape() && brep->Shape().ShapeType() == TopAbs_VERTEX)
    {
        point  = BRep_Tool::Pnt(TopoDS::Vertex(brep->Shape()));
        sommet = true;
        return true;
    }

    // Arête ou face : point touché par le rayon de visée
    const auto& selecteur = m_contexte->MainSelector();
    for (Standard_Integer i = 1; i <= selecteur->NbPicked(); ++i)
    {
        if (selecteur->Picked(i).get() == proprietaire.get())
        {
            point = selecteur->PickedPoint(i);
            return true;
        }
    }
    return false;
}

bool ViewerWidget::chercherAccroche(const QPoint& ecran, ancrage::Ancrage& choix, bool& libre) const
{
    libre = false;
    if (!m_contexte->HasDetected())
        return false;

    const Handle(StdSelect_BRepOwner) brep = Handle(StdSelect_BRepOwner)::DownCast(m_contexte->DetectedOwner());
    if (brep.IsNull() || !brep->HasShape())
        return false;
    const Handle(AIS_Shape) objet = Handle(AIS_Shape)::DownCast(brep->Selectable());
    if (objet.IsNull())
        return false;
    const int id = idPieceDe(objet);
    if (id == 0)
        return false;

    const TopoDS_Shape piece   = objet->Shape();
    const TopoDS_Shape element = brep->Shape();

    auto cache = m_centresPieces.find(id);
    if (cache == m_centresPieces.end())
        cache = const_cast<ViewerWidget*>(this)->m_centresPieces.emplace(id, ancrage::centreDePiece(piece)).first;

    // Candidats : celui qui est le plus près du curseur, à l'écran, dans un rayon de 14 pixels.
    constexpr double rayonPixels = 14.0;
    double           meilleur    = rayonPixels * rayonPixels;
    bool             trouve      = false;
    for (const ancrage::Ancrage& c : ancrage::candidats(piece, element, id, &cache->second))
    {
        Standard_Integer px = 0, py = 0;
        m_vue->Convert(c.position.X(), c.position.Y(), c.position.Z(), px, py);
        const double dx = px - ecran.x();
        const double dy = py - ecran.y();
        const double d  = dx * dx + dy * dy;
        if (d < meilleur)
        {
            meilleur = d;
            choix    = c;
            trouve   = true;
        }
    }
    if (trouve)
        return true;

    // Aucun point remarquable à proximité : point quelconque de la face ou de l'arête visée.
    gp_Pnt p;
    bool   sommet = false;
    if (!pointMesure(p, sommet))
        return false;
    if (ancrage::surElement(piece, element, id, p, choix))
    {
        libre = true;
        return true;
    }
    choix          = ancrage::Ancrage();
    choix.position = p;
    libre          = true;
    return true;
}

QString ViewerWidget::texteMesure(const gp_Pnt& a, const gp_Pnt& b, bool detail) const
{
    const QLocale lieu;
    const QString distance = lieu.toString(a.Distance(b), 'f', 2);
    if (!detail)
        return QObject::tr("%1 mm").arg(distance);
    return QObject::tr("Distance %1 mm  (dX %2 · dY %3 · dZ %4)")
        .arg(distance,
             lieu.toString(std::abs(b.X() - a.X()), 'f', 2),
             lieu.toString(std::abs(b.Y() - a.Y()), 'f', 2),
             lieu.toString(std::abs(b.Z() - a.Z()), 'f', 2));
}

void ViewerWidget::dessinerSegmentMesure(const gp_Pnt& a, const gp_Pnt& b)
{
    retirerSegmentMesure();

    // Points confondus : pas de trait, mais la valeur 0 reste affichée.
    const bool nulle = a.Distance(b) < 1e-7;

    const Quantity_Color bleu(0.15, 0.50, 1.00, Quantity_TOC_RGB);

    if (!nulle)
    {
        m_ligneMesure = new AIS_Shape(BRepBuilderAPI_MakeEdge(a, b).Edge());
        m_ligneMesure->SetColor(bleu);
        m_ligneMesure->SetWidth(3.0);
        m_contexte->Display(m_ligneMesure, AIS_WireFrame, -1, false);
        // Couche supérieure : le trait reste visible même posé sur une face.
        m_contexte->SetZLayer(m_ligneMesure, Graphic3d_ZLayerId_Topmost);
    }

    gp_Pnt milieu((a.X() + b.X()) / 2.0, (a.Y() + b.Y()) / 2.0, (a.Z() + b.Z()) / 2.0);

    // Le texte est écarté du trait (environ 22 pixels), perpendiculairement à lui à l'écran,
    // du côté « haut » de la vue, pour rester lisible.
    {
        const Handle(Graphic3d_Camera)& camera = m_vue->Camera();
        const gp_Vec axe(a, b);
        gp_Vec       lateral = axe.Crossed(gp_Vec(camera->Direction()));
        if (lateral.Magnitude() < 1e-9 * (1.0 + axe.Magnitude()))
            lateral = gp_Vec(camera->Up()); // trait pointé vers l'observateur
        if (lateral.Magnitude() > 1e-12)
        {
            lateral.Normalize();
            if (lateral.Dot(gp_Vec(camera->Up())) < 0.0)
                lateral.Reverse();
            milieu.Translate(lateral * m_vue->Convert(22));
        }
    }

    m_texteMesure = new AIS_TextLabel();
    m_texteMesure->SetPosition(milieu);
    m_texteMesure->SetText(TCollection_ExtendedString(
        texteMesure(a, nulle ? a : b, false).toUtf8().constData(), true));
    m_texteMesure->SetColor(bleu);
    m_texteMesure->SetHeight(18.0);
    m_contexte->Display(m_texteMesure, 0, -1, false);
    m_contexte->SetZLayer(m_texteMesure, Graphic3d_ZLayerId_Topmost);
}

void ViewerWidget::redessinerMesure()
{
    // Repose les repères et le trait d'après la position actuelle des ancrages.
    const Quantity_Color bleu(0.15, 0.50, 1.00, Quantity_TOC_RGB);
    for (const Handle(AIS_Point)& marqueur : m_marqueursMesure)
        m_contexte->Remove(marqueur, false);
    m_marqueursMesure.clear();
    if (m_mesurePerdueGeste)
    {
        retirerSegmentMesure(); // un point a disparu pendant l'étirement : rien à montrer
        return;
    }
    for (const ancrage::Ancrage& a : m_ancragesMesure)
    {
        Handle(AIS_Point) marqueur;
        afficherMarqueur(marqueur, a.position, bleu);
        m_marqueursMesure.push_back(marqueur);
    }
    if (m_ancragesMesure.size() >= 2)
        dessinerSegmentMesure(m_ancragesMesure[0].position, m_ancragesMesure[1].position);
}

void ViewerWidget::actualiserMesure(const Document& document)
{
    if (m_ancragesMesure.empty())
        return;

    m_centresPieces.clear();
    bool perdue         = false;
    m_mesurePerdueGeste = false;
    for (ancrage::Ancrage& a : m_ancragesMesure)
    {
        if (a.idPiece == 0)
            continue;
        const Piece* piece = document.trouver(a.idPiece);
        if (!piece)
        {
            a.genre   = ancrage::Genre::Libre; // la pièce a disparu : le point reste où il était
            a.idPiece = 0;
            perdue = true;
            continue;
        }
        const auto ancienne = m_formesMesure.find(a.idPiece);
        if (!ancrage::recaler(a, ancienne != m_formesMesure.end() ? ancienne->second : TopoDS_Shape(), piece->forme))
            perdue = true; // l'élément mesuré n'existe plus dans la pièce modifiée
    }

    if (perdue)
    {
        annulerMesurePerdue();
        return;
    }
    if (pointsMesureConfondus())
    {
        annulerMesurePerdue(tr("Mesure annulée : les deux points sont maintenant confondus."));
        return;
    }

    // Mémorise l'état actuel des pièces concernées pour la prochaine fois.
    m_formesMesure.clear();
    for (const ancrage::Ancrage& a : m_ancragesMesure)
    {
        if (a.idPiece == 0)
            continue;
        if (const Piece* piece = document.trouver(a.idPiece))
            m_formesMesure[a.idPiece] = piece->forme;
    }
    redessinerMesure();
}

bool ViewerWidget::pointsMesureConfondus() const
{
    return m_ancragesMesure.size() >= 2
           && m_ancragesMesure[0].position.Distance(m_ancragesMesure[1].position) < 1e-7;
}

void ViewerWidget::annulerMesurePerdue(const QString& message)
{
    // Un des deux points mesurés n'existe plus, ou les deux se confondent : la mesure n'a plus de
    // sens, on l'annule au lieu d'afficher 0.
    effacerMesure();
    masquerBulle();
    emit mesureEffectuee(message.isEmpty() ? tr("Mesure annulée : un des points mesurés n'existe plus.")
                                           : message);
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::memoriserPositionsMesure()
{
    // Au début d'un geste : positions de départ et forme de départ de chaque pièce mesurée.
    m_mesurePerdueGeste = false;
    m_positionsAvantGeste.clear();
    m_ancragesAvantGeste = m_ancragesMesure;
    for (const ancrage::Ancrage& a : m_ancragesMesure)
        m_positionsAvantGeste.push_back(a.position);
}

void ViewerWidget::suivreMesureRigide()
{
    // Pendant un déplacement ou une rotation : les ancrages de la pièce bougent avec elle.
    if (m_ancragesMesure.empty() || m_positionsAvantGeste.size() != m_ancragesMesure.size())
        return;

    for (std::size_t i = 0; i < m_ancragesMesure.size(); ++i)
    {
        ancrage::Ancrage& a = m_ancragesMesure[i];
        if (a.idPiece == 0)
            continue;
        for (const ObjetAffiche& affiche : m_objets)
        {
            if (affiche.idPiece != a.idPiece)
                continue;
            if (std::find(m_objetsDeplaces.begin(), m_objetsDeplaces.end(), affiche.objet) == m_objetsDeplaces.end())
                break;
            a.position = m_positionsAvantGeste[i].Transformed(affiche.objet->LocalTransformation());
            break;
        }
    }
    redessinerMesure();
}

void ViewerWidget::suivreMesureEtirement(const TopoDS_Shape& nouvelle, double distance, bool impossible)
{
    // Pendant l'étirement d'une face : un point situé sur cette face la suit, les autres
    // restent attachés à leur élément dans la pièce modifiée.
    if (m_ancragesMesure.empty() || m_positionsAvantGeste.size() != m_ancragesMesure.size()
        || m_ancragesAvantGeste.size() != m_ancragesMesure.size())
        return;

    const gp_Pnt   pointFace = m_pointFace;
    const gp_Vec   normale   = m_normaleFace;
    const gp_Vec   decalage  = normale.Multiplied(distance);
    const std::function<gp_Pnt(const gp_Pnt&)> prediction = [pointFace, normale, decalage](const gp_Pnt& p) {
        const double hauteur = gp_Vec(pointFace, p).Dot(normale);
        return std::abs(hauteur) < 1e-6 ? p.Translated(decalage) : p;
    };

    bool perdu = false;
    for (std::size_t i = 0; i < m_ancragesMesure.size(); ++i)
    {
        ancrage::Ancrage& a = m_ancragesMesure[i];
        if (m_ancragesAvantGeste[i].idPiece != m_idEtire)
            continue; // (un point perdu au pas précédent n'a plus de pièce : on regarde l'original)
        // On repart de l'ancrage d'origine (numéro d'élément compris) : « m_formeInitiale » est
        // la forme dont il décrit les éléments.
        a = m_ancragesAvantGeste[i];
        if (impossible || !ancrage::recaler(a, m_formeInitiale, nouvelle, prediction))
            perdu = true;
    }
    m_mesurePerdueGeste = perdu || pointsMesureConfondus();
    redessinerMesure();
}

// Pendant le geste : les points de mesure situés sur la face étirée la suivent immédiatement
// (déplacés de « distance » le long de la normale) ; les autres restent en place. Le calcul exact,
// qui suit les éléments de la pièce recalculée, reprend la main quand la pièce est prête.
void ViewerWidget::suivreMesureApercu(double distance)
{
    if (m_ancragesMesure.empty() || m_positionsAvantGeste.size() != m_ancragesMesure.size()
        || m_ancragesAvantGeste.size() != m_ancragesMesure.size())
        return;

    const gp_Vec decalage = m_normaleFace.Multiplied(distance);
    for (std::size_t i = 0; i < m_ancragesMesure.size(); ++i)
    {
        if (m_ancragesAvantGeste[i].idPiece != m_idEtire)
            continue;
        ancrage::Ancrage a = m_ancragesAvantGeste[i];
        const double hauteur = gp_Vec(m_pointFace, m_positionsAvantGeste[i]).Dot(m_normaleFace);
        a.position = std::abs(hauteur) < 1e-6 ? m_positionsAvantGeste[i].Translated(decalage)
                                              : m_positionsAvantGeste[i];
        m_ancragesMesure[i] = a;
    }
    m_mesurePerdueGeste = false;
    redessinerMesure();
}

void ViewerWidget::mettreAJourApercuMesure(const QPoint& ecran)
{
    // Accroche : un repère vert montre le point remarquable visé. Après le premier point,
    // un trait bleu suit le curseur et la bulle donne la distance en direct.
    ancrage::Ancrage choix;
    bool             libre = false;
    const bool       trouve = chercherAccroche(ecran, choix, libre);

    if (trouve && !libre)
        afficherMarqueur(m_marqueurAccroche, choix.position, Quantity_Color(0.10, 0.80, 0.25, Quantity_TOC_RGB));
    else
        retirerMarqueurAccroche();

    const QString nom = (trouve && !libre) ? nomAccroche(choix.genre) : QString();

    if (m_ancragesMesure.size() == 1)
    {
        const gp_Pnt& depart = m_ancragesMesure.front().position;
        gp_Pnt        p;
        if (trouve)
        {
            p = choix.position;
        }
        else
        {
            // Hors des pièces : point du rayon de visée le plus proche du premier point
            gp_Pnt origine;
            gp_Vec direction;
            if (!rayonSousCurseur(ecran, origine, direction) || direction.SquareMagnitude() < 1e-18)
                return;
            const double t = gp_Vec(origine, depart).Dot(direction) / direction.SquareMagnitude();
            p = origine.Translated(direction * t);
        }
        dessinerSegmentMesure(depart, p);
        QString texte = texteMesure(depart, p, true);
        if (!nom.isEmpty())
            texte += QStringLiteral("\n") + nom;
        afficherBulle(texte);
    }
    else if (!nom.isEmpty())
    {
        afficherBulle(nom);
    }
    else
    {
        masquerBulle();
    }
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::ajouterPointMesure(const QPoint& ecran)
{
    pointerCurseur(ecran);

    ancrage::Ancrage choix;
    bool             libre = false;
    if (!chercherAccroche(ecran, choix, libre))
        return;

    if (m_ancragesMesure.size() >= 2)
    {
        effacerMesure(); // nouvelle mesure
        masquerBulle();
    }

    m_ancragesMesure.push_back(choix);
    if (choix.idPiece != 0)
    {
        // Forme de la pièce à cet instant : sert à retrouver l'élément après une modification.
        for (const ObjetAffiche& affiche : m_objets)
        {
            if (affiche.idPiece == choix.idPiece)
                m_formesMesure[choix.idPiece] = affiche.objet->Shape();
        }
    }
    retirerMarqueurAccroche();
    redessinerMesure();

    if (m_ancragesMesure.size() == 1)
    {
        emit messageApercu(tr("Mesure : premier point posé. Cliquez sur le second point."));
    }
    else if (pointsMesureConfondus())
    {
        annulerMesurePerdue(tr("Mesure annulée : les deux points sont au même endroit."));
    }
    else
    {
        masquerBulle();
        emit mesureEffectuee(texteMesure(m_ancragesMesure[0].position, m_ancragesMesure[1].position, true));
    }
    m_dernierSurvol.Nullify();
    m_contexte->UpdateCurrentViewer();
}
