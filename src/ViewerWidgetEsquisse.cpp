// Esquisse : tracé des profils, aimantation, cotes et saisie au clavier.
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


void ViewerWidget::demarrerEsquisse(const gp_Pnt& origine, const gp_Dir& normale)
{
    if (m_mesureActive)
        arreterMesure();
    arreterEsquisse();

    // Direction « u » du plan : X du monde, ou Z pour un plan vertical
    const gp_Dir indice = std::abs(normale.Z()) > 0.9 ? gp_Dir(1.0, 0.0, 0.0) : gp_Dir(0.0, 0.0, 1.0);
    m_repere = gp_Ax3(origine, normale, indice);

    m_esquisseActive = true;
    m_outilEsquisse  = OutilEsquisse::Rectangle;
    m_pointsEnCours.clear();
    m_profils.clear();
    m_descriptions.clear();

    // La vue se place face au plan d'esquisse
    m_vue->SetProj(normale.X(), normale.Y(), normale.Z());
    recadrer();
}

void ViewerWidget::arreterEsquisse()
{
    masquerBulle();
    effacerApercu();
    if (!m_objetCotes.IsNull())
    {
        m_contexte->Remove(m_objetCotes, false);
        m_objetCotes.Nullify();
    }
    if (!m_objetProfils.IsNull())
    {
        m_contexte->Remove(m_objetProfils, false);
        m_objetProfils.Nullify();
    }
    m_pointsEnCours.clear();
    m_profils.clear();
    m_descriptions.clear();
    m_esquisseActive = false;
    m_saisie.clear();
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::definirOutilEsquisse(OutilEsquisse outil)
{
    m_outilEsquisse = outil;
    m_pointsEnCours.clear();
    m_saisie.clear();
    effacerApercu();
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::effacerDernierProfil()
{
    if (!m_profils.empty())
        m_profils.pop_back();
    if (!m_descriptions.empty())
        m_descriptions.pop_back();
    mettreAJourAffichageEsquisse();
}

Esquisse ViewerWidget::esquisseCourante() const
{
    Esquisse e;
    e.origine = m_repere.Location();
    e.normale = m_repere.Direction();
    e.axeU    = m_repere.XDirection();
    e.profils = m_descriptions;
    return e;
}

bool ViewerWidget::pointSurEsquisse(const QPoint& ecran, gp_Pnt2d& uv) const
{
    gp_Pnt origine;
    gp_Vec direction;
    if (!rayonSousCurseur(ecran, origine, direction))
        return false;

    const gp_Vec normale(m_repere.Direction());
    const double denominateur = normale.Dot(direction);
    if (std::abs(denominateur) < 0.05)
        return false; // plan vu de profil

    const double t = normale.Dot(gp_Vec(origine, m_repere.Location())) / denominateur;
    const gp_Pnt  sur(origine.X() + t * direction.X(),
                      origine.Y() + t * direction.Y(),
                      origine.Z() + t * direction.Z());
    const gp_Vec  w(m_repere.Location(), sur);

    // En esquisse, la position se règle toujours au dixième de mm (sauf mode « Libre »)
    auto aimanterEsquisse = [this](double valeur) {
        if (m_pasAimantation <= 0.0)
            return valeur;
        const double pas = std::min(m_pasAimantation, 0.1);
        return std::round(valeur / pas) * pas;
    };
    uv = gp_Pnt2d(aimanterEsquisse(w.Dot(gp_Vec(m_repere.XDirection()))),
                  aimanterEsquisse(w.Dot(gp_Vec(m_repere.YDirection()))));
    return true;
}

gp_Pnt ViewerWidget::point3D(const gp_Pnt2d& uv) const
{
    const gp_Vec deplacement = gp_Vec(m_repere.XDirection()) * uv.X()
                             + gp_Vec(m_repere.YDirection()) * uv.Y();
    return m_repere.Location().Translated(deplacement);
}

TopoDS_Wire ViewerWidget::construireProfil(const std::vector<gp_Pnt2d>& points,
                                           const gp_Pnt2d* courant, bool ferme) const
{
    try
    {
        switch (m_outilEsquisse)
        {
        case OutilEsquisse::Rectangle:
        {
            if (points.size() != 1 || !courant)
                return TopoDS_Wire();
            const gp_Pnt2d a = points[0];
            const gp_Pnt2d b = *courant;
            if (std::abs(a.X() - b.X()) < 1e-6 || std::abs(a.Y() - b.Y()) < 1e-6)
                return TopoDS_Wire();

            BRepBuilderAPI_MakePolygon polygone(point3D(gp_Pnt2d(a.X(), a.Y())),
                                                point3D(gp_Pnt2d(b.X(), a.Y())),
                                                point3D(gp_Pnt2d(b.X(), b.Y())),
                                                point3D(gp_Pnt2d(a.X(), b.Y())), true);
            return polygone.IsDone() ? polygone.Wire() : TopoDS_Wire();
        }

        case OutilEsquisse::Cercle:
        {
            if (points.size() != 1 || !courant)
                return TopoDS_Wire();
            const double rayon = points[0].Distance(*courant);
            if (rayon < 1e-6)
                return TopoDS_Wire();

            const gp_Circ cercle(gp_Ax2(point3D(points[0]), m_repere.Direction(), m_repere.XDirection()),
                                 rayon);
            BRepBuilderAPI_MakeEdge arete(cercle);
            if (!arete.IsDone())
                return TopoDS_Wire();
            BRepBuilderAPI_MakeWire fil(arete.Edge());
            return fil.IsDone() ? fil.Wire() : TopoDS_Wire();
        }

        case OutilEsquisse::Polygone:
        {
            std::vector<gp_Pnt2d> sommets = points;
            if (courant && !ferme)
                sommets.push_back(*courant);

            BRepBuilderAPI_MakePolygon polygone;
            const gp_Pnt2d* precedent = nullptr;
            int nombre = 0;
            for (const gp_Pnt2d& sommet : sommets)
            {
                if (precedent && precedent->Distance(sommet) < 1e-6)
                    continue;
                polygone.Add(point3D(sommet));
                precedent = &sommet;
                ++nombre;
            }
            if (nombre < (ferme ? 3 : 2))
                return TopoDS_Wire();
            if (ferme)
                polygone.Close();
            return polygone.IsDone() ? polygone.Wire() : TopoDS_Wire();
        }
        }
    }
    catch (const Standard_Failure&)
    {
    }
    return TopoDS_Wire();
}

void ViewerWidget::effacerApercu()
{
    if (!m_objetApercu.IsNull())
    {
        m_contexte->Remove(m_objetApercu, false);
        m_objetApercu.Nullify();
    }
    if (!m_objetGuide.IsNull())
    {
        m_contexte->Remove(m_objetGuide, false);
        m_objetGuide.Nullify();
    }
    if (!m_marqueurAimant.IsNull())
    {
        m_contexte->Remove(m_marqueurAimant, false);
        m_marqueurAimant.Nullify();
    }
}

// Points auxquels le polygone en cours peut s'accrocher : sommets déjà posés,
// sommets / centres des profils terminés et origine de l'esquisse.
std::vector<gp_Pnt2d> ViewerWidget::pointsRemarquables() const
{
    std::vector<gp_Pnt2d> pts;
    for (const Profil& p : m_descriptions)
    {
        const std::vector<double>& v = p.v;
        switch (p.type)
        {
        case TypeProfil::Rectangle:
            if (v.size() >= 4)
            {
                pts.emplace_back(v[0], v[1]);
                pts.emplace_back(v[0] + v[2], v[1]);
                pts.emplace_back(v[0] + v[2], v[1] + v[3]);
                pts.emplace_back(v[0], v[1] + v[3]);
                pts.emplace_back(v[0] + v[2] * 0.5, v[1] + v[3] * 0.5);
            }
            break;
        case TypeProfil::Cercle:
            if (v.size() >= 3)
            {
                pts.emplace_back(v[0], v[1]);
                pts.emplace_back(v[0] + v[2], v[1]);
                pts.emplace_back(v[0] - v[2], v[1]);
                pts.emplace_back(v[0], v[1] + v[2]);
                pts.emplace_back(v[0], v[1] - v[2]);
            }
            break;
        case TypeProfil::Polygone:
            for (std::size_t i = 0; i + 1 < v.size(); i += 2)
                pts.emplace_back(v[i], v[i + 1]);
            break;
        }
    }
    pts.emplace_back(0.0, 0.0);
    return pts;
}

// Corrige la position brute de la souris pour le tracé d'un polygone.
// Priorités : 1) sommet existant (surtout le 1er, pour fermer) ; 2) alignement en X et/ou Y
// avec un point existant ; 3) direction « ronde » du nouveau côté (multiples du pas d'angle,
// parallèle ou perpendiculaire au côté précédent), longueur arrondie au dixième de mm.
// La zone d'accroche est mesurée en pixels : elle reste la même quel que soit le zoom.
gp_Pnt2d ViewerWidget::aimanterPolygone(const QPoint& ecran, const gp_Pnt2d& brut)
{
    m_typeAimant = 0;
    m_aimantFermeture = false;
    m_indiceAimant.clear();
    m_guidesAimant.clear();

    // Taille d'un pixel en mm dans le plan d'esquisse
    double mmParPixel = 0.0;
    {
        gp_Pnt2d a, b;
        const QPoint voisin = ecran + QPoint(20, 0);
        if (pointSurEsquisse(ecran, a) && pointSurEsquisse(voisin, b))
            mmParPixel = a.Distance(b) / 20.0;
    }
    if (mmParPixel <= 1e-9)
        return brut;
    const double rayon = 12.0 * mmParPixel; // zone d'accroche aux points
    const double bande = 7.0 * mmParPixel;  // zone d'accroche aux alignements / angles

    const std::vector<gp_Pnt2d>& enCours = m_pointsEnCours;

    // 1) Sommets
    //    a) fermeture sur le 1er sommet (zone un peu plus large)
    if (enCours.size() >= 3 && enCours.front().Distance(brut) <= rayon * 1.5)
    {
        m_typeAimant = 1;
        m_aimantFermeture = true;
        m_indiceAimant = QObject::tr("Fermer le polygone");
        return enCours.front();
    }
    //    b) autres sommets
    std::vector<gp_Pnt2d> candidats = pointsRemarquables();
    for (std::size_t i = 0; i < enCours.size(); ++i)
        candidats.push_back(enCours[i]);

    const gp_Pnt2d* meilleur = nullptr;
    double          meilleureDistance = rayon;
    for (const gp_Pnt2d& p : candidats)
    {
        const double d = p.Distance(brut);
        if (d <= meilleureDistance)
        {
            meilleureDistance = d;
            meilleur = &p;
        }
    }
    if (meilleur)
    {
        m_typeAimant = 1;
        m_indiceAimant = QObject::tr("Sommet existant");
        return *meilleur;
    }

    // 2) Alignements avec les points existants
    double  dxMin = bande, dyMin = bande;
    const gp_Pnt2d* alignX = nullptr; // point dont on reprend X
    const gp_Pnt2d* alignY = nullptr;
    for (const gp_Pnt2d& p : candidats)
    {
        const double dx = std::abs(p.X() - brut.X());
        const double dy = std::abs(p.Y() - brut.Y());
        if (dx < dxMin) { dxMin = dx; alignX = &p; }
        if (dy < dyMin) { dyMin = dy; alignY = &p; }
    }
    if (alignX || alignY)
    {
        gp_Pnt2d resultat = brut;
        if (alignX) resultat.SetX(alignX->X());
        if (alignY) resultat.SetY(alignY->Y());
        // Sans alignement dans l'autre direction, on garde le dixième de mm (déjà appliqué)
        m_typeAimant = 2;
        if (alignX && alignY) m_indiceAimant = QObject::tr("Aligné en X et en Y");
        else if (alignX)      m_indiceAimant = QObject::tr("Aligné en X (vertical)");
        else                  m_indiceAimant = QObject::tr("Aligné en Y (horizontal)");
        if (alignX) { m_guidesAimant.push_back(*alignX); m_guidesAimant.push_back(resultat); }
        if (alignY) { m_guidesAimant.push_back(*alignY); m_guidesAimant.push_back(resultat); }
        return resultat;
    }

    // 3) Direction « ronde » du nouveau côté
    if (!enCours.empty())
    {
        const gp_Pnt2d& depart = enCours.back();
        const double dx = brut.X() - depart.X();
        const double dy = brut.Y() - depart.Y();
        const double longueur = std::hypot(dx, dy);
        if (longueur > 4.0 * mmParPixel)
        {
            const double pi = 3.14159265358979323846;
            const double pas = (m_pasAngle > 0.0 ? m_pasAngle : 15.0) * pi / 180.0;
            const double angle = std::atan2(dy, dx);

            std::vector<std::pair<double, QString>> directions;
            const int nombrePas = static_cast<int>(std::round(2.0 * pi / pas));
            for (int k = 0; k < nombrePas; ++k)
                directions.emplace_back(k * pas, QObject::tr("Angle %1°")
                                        .arg(QLocale().toString(k * pas * 180.0 / pi, 'f', 0)));
            if (enCours.size() >= 2)
            {
                const gp_Pnt2d& avant = enCours[enCours.size() - 2];
                const double prec = std::atan2(depart.Y() - avant.Y(), depart.X() - avant.X());
                directions.emplace_back(prec,              QObject::tr("Parallèle au côté précédent"));
                directions.emplace_back(prec + pi,         QObject::tr("Parallèle au côté précédent"));
                directions.emplace_back(prec + pi / 2.0,   QObject::tr("Perpendiculaire au côté précédent"));
                directions.emplace_back(prec - pi / 2.0,   QObject::tr("Perpendiculaire au côté précédent"));
            }

            double ecartMin = bande;
            double angleRetenu = 0.0;
            QString texte;
            bool trouve = false;
            for (const auto& d : directions)
            {
                // distance de la souris à la demi-droite
                const double ux = std::cos(d.first), uy = std::sin(d.first);
                const double proj = dx * ux + dy * uy;
                if (proj <= 0.0)
                    continue;
                const double ecart = std::abs(-dx * uy + dy * ux);
                if (ecart < ecartMin)
                {
                    ecartMin = ecart;
                    angleRetenu = d.first;
                    texte = d.second;
                    trouve = true;
                }
            }
            if (trouve)
            {
                const double ux = std::cos(angleRetenu), uy = std::sin(angleRetenu);
                double l = dx * ux + dy * uy;
                l = std::max(0.1, std::round(l * 10.0) / 10.0);
                gp_Pnt2d resultat(depart.X() + l * ux, depart.Y() + l * uy);
                m_typeAimant = 3;
                m_indiceAimant = texte;
                m_guidesAimant.push_back(depart);
                m_guidesAimant.push_back(resultat);
                return resultat;
            }
        }
    }
    return brut;
}

void ViewerWidget::mettreAJourApercu(const gp_Pnt2d& uv)
{
    effacerApercu();

    if (!m_pointsEnCours.empty())
    {
        const TopoDS_Wire contour = construireProfil(m_pointsEnCours, &uv, false);
        if (!contour.IsNull())
        {
            m_objetApercu = new AIS_Shape(contour);
            m_objetApercu->SetColor(Quantity_Color(1.0, 0.85, 0.1, Quantity_TOC_RGB));
            m_objetApercu->SetWidth(2.5);
            m_contexte->Display(m_objetApercu, AIS_WireFrame, -1, false);
            // Couche supérieure : sinon la face sélectionnée (surbrillance) recouvre le trait
            m_contexte->SetZLayer(m_objetApercu, Graphic3d_ZLayerId_Topmost);
        }

        const QLocale lieu;
        const gp_Pnt2d& depart = m_pointsEnCours.front();
        {
            auto n = [&lieu](double valeur) { return lieu.toString(valeur, 'f', 2); };
            QString bulle;
            if (m_outilEsquisse == OutilEsquisse::Rectangle)
                bulle = QObject::tr("L %1 × H %2 mm").arg(n(std::abs(uv.X() - depart.X())),
                                                          n(std::abs(uv.Y() - depart.Y())));
            else if (m_outilEsquisse == OutilEsquisse::Cercle)
                bulle = QObject::tr("R %1 mm · Ø %2 mm").arg(n(depart.Distance(uv)), n(2.0 * depart.Distance(uv)));
            else
            {
                const gp_Pnt2d& dernier = m_pointsEnCours.back();
                const double    angle   = std::atan2(uv.Y() - dernier.Y(), uv.X() - dernier.X()) * 180.0 / 3.14159265358979323846;
                bulle = QObject::tr("Longueur %1 mm · angle %2°").arg(n(dernier.Distance(uv)), n(angle));
            }
            bulle += QStringLiteral("\n") + QObject::tr("X %1 · Y %2").arg(n(uv.X()), n(uv.Y()));
            if (m_typeAimant != 0 && !m_indiceAimant.isEmpty())
                bulle += QStringLiteral("\n● ") + m_indiceAimant;
            afficherBulle(bulle);
        }
        if (m_outilEsquisse == OutilEsquisse::Rectangle)
            emit messageApercu(QObject::tr("Rectangle : %1 × %2 mm")
                                   .arg(lieu.toString(std::abs(uv.X() - depart.X()), 'f', 2),
                                        lieu.toString(std::abs(uv.Y() - depart.Y()), 'f', 2)));
        else if (m_outilEsquisse == OutilEsquisse::Cercle)
            emit messageApercu(QObject::tr("Cercle : rayon %1 mm, diamètre %2 mm")
                                   .arg(lieu.toString(depart.Distance(uv), 'f', 2),
                                        lieu.toString(2.0 * depart.Distance(uv), 'f', 2)));
        else
            emit messageApercu(QObject::tr("Polygone : %1 sommet(s) — Entrée ou clic sur le 1er sommet pour fermer")
                                   .arg(static_cast<int>(m_pointsEnCours.size())));
    }
    else
    {
        const QLocale lieu;
        afficherBulle(QObject::tr("X %1 · Y %2").arg(lieu.toString(uv.X(), 'f', 2), lieu.toString(uv.Y(), 'f', 2)));
        emit messageApercu(QObject::tr("Esquisse : position (%1 ; %2) mm")
                               .arg(lieu.toString(uv.X(), 'f', 2), lieu.toString(uv.Y(), 'f', 2)));
    }
    // Retour visuel de l'aimantation (polygone)
    if (m_outilEsquisse == OutilEsquisse::Polygone && m_typeAimant != 0)
    {
        if (!m_guidesAimant.empty())
        {
            BRep_Builder constructeur;
            TopoDS_Compound guides;
            constructeur.MakeCompound(guides);
            bool vide = true;
            for (std::size_t i = 0; i + 1 < m_guidesAimant.size(); i += 2)
            {
                const gp_Pnt a = point3D(m_guidesAimant[i]);
                const gp_Pnt b = point3D(m_guidesAimant[i + 1]);
                if (a.Distance(b) < 1e-6)
                    continue;
                constructeur.Add(guides, BRepBuilderAPI_MakeEdge(a, b).Edge());
                vide = false;
            }
            if (!vide)
            {
                m_objetGuide = new AIS_Shape(guides);
                m_objetGuide->SetColor(Quantity_Color(0.1, 0.75, 0.95, Quantity_TOC_RGB));
                m_objetGuide->SetWidth(1.5);
                m_contexte->Display(m_objetGuide, AIS_WireFrame, -1, false);
                m_objetGuide->Attributes()->WireAspect()->SetTypeOfLine(Aspect_TOL_DASH);
                m_contexte->SetZLayer(m_objetGuide, Graphic3d_ZLayerId_Topmost);
            }
        }
        if (m_typeAimant == 1)
            afficherMarqueur(m_marqueurAimant, point3D(uv), Quantity_Color(0.1, 0.85, 0.2, Quantity_TOC_RGB));
    }
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::ajouterProfil(const TopoDS_Wire& contour, const Profil& description)
{
    if (contour.IsNull())
        return;

    BRepBuilderAPI_MakeFace face(contour, true);
    if (!face.IsDone())
        return;

    m_profils.push_back(face.Face());
    m_descriptions.push_back(description);
    mettreAJourAffichageEsquisse();
}

void ViewerWidget::fermerPolygone()
{
    if (m_outilEsquisse != OutilEsquisse::Polygone || m_pointsEnCours.size() < 3)
        return;

    Profil description;
    description.type = TypeProfil::Polygone;
    for (const gp_Pnt2d& sommet : m_pointsEnCours)
    {
        description.v.push_back(sommet.X());
        description.v.push_back(sommet.Y());
    }
    ajouterProfil(construireProfil(m_pointsEnCours, nullptr, true), description);
    m_pointsEnCours.clear();
    effacerApercu();
    m_contexte->UpdateCurrentViewer();
}

void ViewerWidget::placerPointEsquisse(const QPoint& ecran)
{
    gp_Pnt2d uv;
    if (!pointSurEsquisse(ecran, uv))
        return;

    gp_Pnt2d saisi;
    const bool saisieClavier = !m_saisie.isEmpty() && pointDepuisSaisie(saisi);
    if (saisieClavier)
        uv = saisi;
    else if (m_outilEsquisse == OutilEsquisse::Polygone)
        uv = aimanterPolygone(ecran, uv);
    m_dernierUV = uv;
    const bool fermeture = !saisieClavier && m_aimantFermeture;
    m_typeAimant = 0;
    m_aimantFermeture = false;
    if (fermeture && m_outilEsquisse == OutilEsquisse::Polygone && m_pointsEnCours.size() >= 3)
    {
        m_saisie.clear();
        fermerPolygone();
        return;
    }
    validerPointEsquisse(uv);
}

void ViewerWidget::validerPointEsquisse(const gp_Pnt2d& uv)
{
    m_saisie.clear();

    switch (m_outilEsquisse)
    {
    case OutilEsquisse::Rectangle:
    case OutilEsquisse::Cercle:
        if (m_pointsEnCours.empty())
        {
            m_pointsEnCours.push_back(uv);
        }
        else
        {
            Profil description;
            const gp_Pnt2d depart = m_pointsEnCours.front();
            if (m_outilEsquisse == OutilEsquisse::Rectangle)
            {
                description.type = TypeProfil::Rectangle;
                description.v = {std::min(depart.X(), uv.X()), std::min(depart.Y(), uv.Y()),
                                 std::abs(uv.X() - depart.X()), std::abs(uv.Y() - depart.Y())};
            }
            else
            {
                description.type = TypeProfil::Cercle;
                description.v = {depart.X(), depart.Y(), depart.Distance(uv)};
            }
            ajouterProfil(construireProfil(m_pointsEnCours, &uv, true), description);
            m_pointsEnCours.clear();
            effacerApercu();
            m_contexte->UpdateCurrentViewer();
        }
        break;

    case OutilEsquisse::Polygone:
    {
        const double tolerance = std::max(0.5, m_pasAimantation * 0.5);
        if (m_pointsEnCours.size() >= 3 && m_pointsEnCours.front().Distance(uv) < tolerance)
        {
            fermerPolygone();
        }
        else if (m_pointsEnCours.empty() || m_pointsEnCours.back().Distance(uv) > 1e-6)
        {
            m_pointsEnCours.push_back(uv);
        }
        break;
    }
    }
}

void ViewerWidget::mettreAJourAffichageEsquisse()
{
    if (!m_objetProfils.IsNull())
    {
        m_contexte->Remove(m_objetProfils, false);
        m_objetProfils.Nullify();
    }

    if (!m_profils.empty())
    {
        BRep_Builder constructeur;
        TopoDS_Compound ensemble;
        constructeur.MakeCompound(ensemble);
        for (const TopoDS_Shape& profil : m_profils)
            constructeur.Add(ensemble, profil);

        m_objetProfils = new AIS_Shape(ensemble);
        m_objetProfils->SetColor(Quantity_Color(0.2, 0.8, 1.0, Quantity_TOC_RGB));
        m_objetProfils->SetTransparency(0.5);
        m_objetProfils->SetWidth(2.5);
        m_objetProfils->Attributes()->SetFaceBoundaryDraw(true);
        m_objetProfils->Attributes()->SetFaceBoundaryAspect(
            new Prs3d_LineAspect(Quantity_Color(0.2, 0.8, 1.0, Quantity_TOC_RGB), Aspect_TOL_SOLID, 2.5));
        m_contexte->Display(m_objetProfils, AIS_Shaded, -1, false);
        m_contexte->SetZLayer(m_objetProfils, Graphic3d_ZLayerId_Topmost);
    }
    mettreAJourCotes();
    m_contexte->UpdateCurrentViewer();
}

namespace
{
std::string valeurCote(double v, const char* prefixe = "")
{
    char tampon[64];
    std::snprintf(tampon, sizeof(tampon), "%s%.2f", prefixe, v);
    return tampon;
}
} // namespace

TopoDS_Shape ViewerWidget::faceDepuisProfil(const Profil& profil) const
{
    try
    {
        const std::vector<double>& v = profil.v;
        TopoDS_Wire                contour;
        switch (profil.type)
        {
        case TypeProfil::Rectangle:
        {
            if (v.size() < 4)
                return TopoDS_Shape();
            BRepBuilderAPI_MakePolygon polygone(point3D(gp_Pnt2d(v[0], v[1])),
                                                point3D(gp_Pnt2d(v[0] + v[2], v[1])),
                                                point3D(gp_Pnt2d(v[0] + v[2], v[1] + v[3])),
                                                point3D(gp_Pnt2d(v[0], v[1] + v[3])), true);
            if (!polygone.IsDone())
                return TopoDS_Shape();
            contour = polygone.Wire();
            break;
        }
        case TypeProfil::Cercle:
        {
            if (v.size() < 3 || v[2] < 1e-6)
                return TopoDS_Shape();
            const gp_Circ cercle(gp_Ax2(point3D(gp_Pnt2d(v[0], v[1])), m_repere.Direction(), m_repere.XDirection()), v[2]);
            BRepBuilderAPI_MakeEdge arete(cercle);
            if (!arete.IsDone())
                return TopoDS_Shape();
            BRepBuilderAPI_MakeWire fil(arete.Edge());
            if (!fil.IsDone())
                return TopoDS_Shape();
            contour = fil.Wire();
            break;
        }
        case TypeProfil::Polygone:
        {
            if (v.size() < 6)
                return TopoDS_Shape();
            BRepBuilderAPI_MakePolygon polygone;
            for (size_t i = 0; i + 1 < v.size(); i += 2)
                polygone.Add(point3D(gp_Pnt2d(v[i], v[i + 1])));
            polygone.Close();
            if (!polygone.IsDone())
                return TopoDS_Shape();
            contour = polygone.Wire();
            break;
        }
        }
        BRepBuilderAPI_MakeFace face(contour, true);
        return face.IsDone() ? TopoDS_Shape(face.Face()) : TopoDS_Shape();
    }
    catch (const Standard_Failure&)
    {
        return TopoDS_Shape();
    }
}

bool ViewerWidget::modifierCote(const InfoCote& info, double valeur)
{
    if (info.profil < 0 || info.profil >= static_cast<int>(m_descriptions.size()) || valeur < 0.01)
        return false;

    Profil nouveau = m_descriptions[static_cast<size_t>(info.profil)];
    std::vector<double>& v = nouveau.v;
    switch (info.genre)
    {
    case 0: v[2] = valeur; break;       // largeur du rectangle
    case 1: v[3] = valeur; break;       // hauteur du rectangle
    case 2: v[2] = valeur / 2.0; break; // diamètre du cercle -> rayon
    case 3:                             // côté d'un polygone : on déplace son sommet d'arrivée
    {
        const size_t n = v.size() / 2;
        const size_t i = static_cast<size_t>(info.indice);
        const size_t j = (i + 1) % n;
        const double dx = v[2 * j] - v[2 * i];
        const double dy = v[2 * j + 1] - v[2 * i + 1];
        const double l  = std::hypot(dx, dy);
        if (l < 1e-9)
            return false;
        v[2 * j]     = v[2 * i] + dx / l * valeur;
        v[2 * j + 1] = v[2 * i + 1] + dy / l * valeur;
        break;
    }
    default: return false;
    }

    const TopoDS_Shape face = faceDepuisProfil(nouveau);
    if (face.IsNull())
        return false;
    m_descriptions[static_cast<size_t>(info.profil)] = nouveau;
    m_profils[static_cast<size_t>(info.profil)]      = face;
    mettreAJourAffichageEsquisse();
    return true;
}

void ViewerWidget::mouseDoubleClickEvent(QMouseEvent* evenement)
{
    // En esquisse, un double-clic sur une cote permet de changer sa valeur
    if (m_esquisseActive && evenement->button() == Qt::LeftButton)
    {
        const QPoint position = versPixels(evenement->position());
        int          meilleur = -1;
        double       distance = 1e9;
        auto versEcran = [this](const gp_Pnt& p) {
            Standard_Integer px = 0, py = 0;
            m_vue->Convert(p.X(), p.Y(), p.Z(), px, py);
            return QPointF(px, py);
        };
        for (size_t i = 0; i < m_infosCotes.size(); ++i)
        {
            // Proximité du nombre (40 px) ou du trait de cote (12 px) : on garde le plus proche
            const QPointF texte = versEcran(m_infosCotes[i].position);
            double        d     = std::hypot(texte.x() - position.x(), texte.y() - position.y());
            if (d > 40.0)
                d = 1e9;

            const QPointF a  = versEcran(m_infosCotes[i].debut);
            const QPointF b  = versEcran(m_infosCotes[i].fin);
            const QPointF ab = b - a;
            const double  l2 = ab.x() * ab.x() + ab.y() * ab.y();
            double        t  = l2 > 1e-9 ? ((position.x() - a.x()) * ab.x() + (position.y() - a.y()) * ab.y()) / l2 : 0.0;
            t                = std::max(0.0, std::min(1.0, t));
            const double dSegment = std::hypot(a.x() + t * ab.x() - position.x(), a.y() + t * ab.y() - position.y());
            if (dSegment <= 12.0)
                d = std::min(d, dSegment);

            if (d < distance)
            {
                distance = d;
                meilleur = static_cast<int>(i);
            }
        }
        if (distance > 1e8)
            meilleur = -1;

        if (meilleur >= 0)
        {
            // Le premier clic du double-clic a pu poser un point : on l'annule
            m_pointsEnCours.clear();
            m_saisie.clear();
            effacerApercu();
            masquerBulle();
            m_contexte->UpdateCurrentViewer();
            m_ignorerRelache = true;

            const InfoCote info   = m_infosCotes[static_cast<size_t>(meilleur)];
            bool           ok     = false;
            const double   valeur = QInputDialog::getDouble(this, QObject::tr("Modifier la cote"),
                                                            QObject::tr("Nouvelle valeur (mm) :"), info.valeur,
                                                            0.01, 100000.0, 2, &ok);
            if (ok && !modifierCote(info, valeur))
                emit messageApercu(QObject::tr("Cette valeur est impossible pour ce profil."));
            return;
        }
    }
    if (m_esquisseActive && evenement->button() == Qt::LeftButton)
        emit messageApercu(QObject::tr("Aucune cote à cet endroit : double-cliquez sur le nombre d'une cote (%1 cote(s) affichée(s)).")
                               .arg(static_cast<int>(m_infosCotes.size())));
    QWidget::mouseDoubleClickEvent(evenement);
}

void ViewerWidget::mettreAJourCotes()
{
    if (!m_objetCotes.IsNull())
    {
        m_contexte->Remove(m_objetCotes, false);
        m_objetCotes.Nullify();
    }

    const gp_Vec axeU(m_repere.XDirection());
    const gp_Vec axeV(m_repere.YDirection());
    auto clamp = [](double valeur, double mini, double maxi) { return std::max(mini, std::min(maxi, valeur)); };

    m_infosCotes.clear();
    std::vector<Cote> cotes;
    size_t            numeroProfil = 0;
    auto ajouter = [&](const Cote& cote, int genre, int indice, double valeur) {
        cotes.push_back(cote);
        InfoCote info;
        info.profil   = static_cast<int>(numeroProfil);
        info.genre    = genre;
        info.indice   = indice;
        info.valeur   = valeur;
        info.position = gp_Pnt((cote.a.X() + cote.b.X()) / 2.0 + cote.decalage.X() + cote.decalageTexte.X(),
                               (cote.a.Y() + cote.b.Y()) / 2.0 + cote.decalage.Y() + cote.decalageTexte.Y(),
                               (cote.a.Z() + cote.b.Z()) / 2.0 + cote.decalage.Z() + cote.decalageTexte.Z());
        info.debut = cote.a.Translated(cote.decalage);
        info.fin   = cote.b.Translated(cote.decalage);
        m_infosCotes.push_back(info);
    };
    for (size_t ip = 0; ip < m_descriptions.size(); ++ip, numeroProfil = ip)
    {
        const Profil& profil = m_descriptions[ip];
        const std::vector<double>& v = profil.v;
        switch (profil.type)
        {
        case TypeProfil::Rectangle:
        {
            if (v.size() < 4)
                break;
            const double u0 = v[0], v0 = v[1], largeur = v[2], hauteur = v[3];
            const double ecart = clamp(0.12 * std::min(std::abs(largeur), std::abs(hauteur)), 1.5, 8.0);

            Cote bas;
            bas.a        = point3D(gp_Pnt2d(u0, v0));
            bas.b        = point3D(gp_Pnt2d(u0 + largeur, v0));
            bas.decalage = axeV * (hauteur >= 0.0 ? -ecart : ecart);
            bas.texte    = valeurCote(std::abs(largeur));
            ajouter(bas, 0, 0, std::abs(largeur));

            Cote cote;
            cote.a        = point3D(gp_Pnt2d(u0 + largeur, v0));
            cote.b        = point3D(gp_Pnt2d(u0 + largeur, v0 + hauteur));
            cote.decalage = axeU * (largeur >= 0.0 ? ecart : -ecart);
            cote.texte    = valeurCote(std::abs(hauteur));
            ajouter(cote, 1, 0, std::abs(hauteur));
            break;
        }
        case TypeProfil::Cercle:
        {
            if (v.size() < 3)
                break;
            Cote diametre;
            diametre.a             = point3D(gp_Pnt2d(v[0] - v[2], v[1]));
            diametre.b             = point3D(gp_Pnt2d(v[0] + v[2], v[1]));
            diametre.attaches      = false;
            diametre.decalageTexte = axeV * clamp(0.25 * v[2], 1.5, 6.0);
            diametre.texte         = valeurCote(2.0 * v[2], "Ø ");
            ajouter(diametre, 2, 0, 2.0 * v[2]);
            break;
        }
        case TypeProfil::Polygone:
        {
            const size_t n = v.size() / 2;
            if (n < 3)
                break;
            double cu = 0.0, cv = 0.0;
            for (size_t i = 0; i < n; ++i)
            {
                cu += v[2 * i];
                cv += v[2 * i + 1];
            }
            cu /= static_cast<double>(n);
            cv /= static_cast<double>(n);

            for (size_t i = 0; i < n; ++i)
            {
                const size_t j = (i + 1) % n;
                const gp_Pnt2d p(v[2 * i], v[2 * i + 1]);
                const gp_Pnt2d q(v[2 * j], v[2 * j + 1]);
                const double   longueur = p.Distance(q);
                if (longueur < 1e-6)
                    continue;

                // Normale du côté, tournée vers l'extérieur du polygone
                double nu = -(q.Y() - p.Y()) / longueur;
                double nv = (q.X() - p.X()) / longueur;
                if (nu * ((p.X() + q.X()) / 2.0 - cu) + nv * ((p.Y() + q.Y()) / 2.0 - cv) < 0.0)
                {
                    nu = -nu;
                    nv = -nv;
                }
                const double ecart = clamp(0.12 * longueur, 1.5, 8.0);

                Cote cote;
                cote.a        = point3D(p);
                cote.b        = point3D(q);
                cote.decalage = (axeU * nu + axeV * nv) * ecart;
                cote.texte    = valeurCote(longueur);
                ajouter(cote, 3, static_cast<int>(i), longueur);
            }
            break;
        }
        }
    }

    if (cotes.empty())
        return;
    m_objetCotes = new CotesEsquisse(cotes);
    m_contexte->Display(m_objetCotes, 0, -1, false);
    m_contexte->SetZLayer(m_objetCotes, Graphic3d_ZLayerId_Topmost);
}

namespace
{

// Nombres contenus dans un texte tapé (séparés par x, espace, ;...), virgule ou point décimal.
std::vector<double> nombresDe(const QString& texte)
{
    std::vector<double> valeurs;
    const QStringList morceaux = texte.split(QRegularExpression(QStringLiteral("[^0-9.,]+")),
                                             Qt::SkipEmptyParts);
    for (QString morceau : morceaux)
    {
        morceau.replace(',', '.');
        bool ok = false;
        const double v = morceau.toDouble(&ok);
        if (ok)
            valeurs.push_back(v);
    }
    return valeurs;
}

} // namespace

bool ViewerWidget::pointDepuisSaisie(gp_Pnt2d& uv) const
{
    if (m_pointsEnCours.empty() || m_saisie.isEmpty())
        return false;

    const std::vector<double> v = nombresDe(m_saisie);
    if (v.empty() || v[0] <= 0.0)
        return false;

    const gp_Pnt2d depart = m_pointsEnCours.back();
    const double sensU = m_dernierUV.X() < depart.X() ? -1.0 : 1.0;
    const double sensV = m_dernierUV.Y() < depart.Y() ? -1.0 : 1.0;

    switch (m_outilEsquisse)
    {
    case OutilEsquisse::Rectangle:
    {
        const double largeur = v[0];
        const double hauteur = v.size() > 1 ? v[1] : v[0]; // une seule valeur : carré
        if (hauteur <= 0.0)
            return false;
        uv = gp_Pnt2d(depart.X() + sensU * largeur, depart.Y() + sensV * hauteur);
        return true;
    }

    case OutilEsquisse::Cercle:
    {
        // « d20 » = diamètre 20 mm ; sinon la valeur est le rayon
        const bool diametre = m_saisie.startsWith('d', Qt::CaseInsensitive);
        uv = gp_Pnt2d(depart.X() + (diametre ? v[0] / 2.0 : v[0]), depart.Y());
        return true;
    }

    case OutilEsquisse::Polygone:
    {
        // Longueur du côté, dans la direction de la souris
        double dx = m_dernierUV.X() - depart.X();
        double dy = m_dernierUV.Y() - depart.Y();
        const double norme = std::hypot(dx, dy);
        if (norme < 1e-9) { dx = 1.0; dy = 0.0; }
        else              { dx /= norme; dy /= norme; }
        uv = gp_Pnt2d(depart.X() + dx * v[0], depart.Y() + dy * v[0]);
        return true;
    }
    }
    return false;
}

void ViewerWidget::rafraichirApercuSaisie()
{
    gp_Pnt2d saisi;
    m_typeAimant = 0;
    if (pointDepuisSaisie(saisi))
        mettreAJourApercu(saisi);

    const QString aide = m_outilEsquisse == OutilEsquisse::Rectangle
                             ? QObject::tr("largeur x hauteur")
                             : (m_outilEsquisse == OutilEsquisse::Cercle ? QObject::tr("rayon (d20 = diamètre)")
                                                                          : QObject::tr("longueur du côté"));
    emit messageApercu(QObject::tr("Cote saisie : %1   [%2] — Entrée pour valider, Retour arrière pour corriger")
                           .arg(m_saisie, aide));
}
