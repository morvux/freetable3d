#include "GrilleAxes.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include <TCollection_AsciiString.hxx>

#include <Aspect_TypeOfLine.hxx>
#include <Graphic3d_ArrayOfSegments.hxx>
#include <Graphic3d_AspectLine3d.hxx>
#include <Graphic3d_Group.hxx>
#include <Prs3d_Text.hxx>
#include <Prs3d_TextAspect.hxx>
#include <TCollection_ExtendedString.hxx>
#include <Graphic3d_HorizontalTextAlignment.hxx>
#include <Graphic3d_VerticalTextAlignment.hxx>
#include <Quantity_Color.hxx>
#include <gp_Pnt.hxx>

namespace
{

// Lignes parallèles à X (y = p) et à Y (x = p) pour p = ±pas, ±2*pas, ...
// On saute les multiples de pasExclu (0 = on ne saute rien) : ils sont dessinés
// par un autre groupe. L'axe lui-même (p = 0) est toujours exclu.
Handle(Graphic3d_ArrayOfSegments) lignesQuadrillage(int demiX, int demiY, int pas, int pasExclu)
{
    std::vector<int> positionsY, positionsX; // y = p (parallèles à X) et x = p (parallèles à Y)
    for (int p = pas; p <= demiY; p += pas)
        if (!(pasExclu > 0 && p % pasExclu == 0))
            positionsY.push_back(p);
    for (int p = pas; p <= demiX; p += pas)
        if (!(pasExclu > 0 && p % pasExclu == 0))
            positionsX.push_back(p);
    if (positionsX.empty() && positionsY.empty())
        return Handle(Graphic3d_ArrayOfSegments)();

    Handle(Graphic3d_ArrayOfSegments) segments = new Graphic3d_ArrayOfSegments(
        static_cast<int>(positionsX.size() + positionsY.size()) * 4);

    const double dx = demiX, dy = demiY;
    for (int p : positionsY)
    {
        segments->AddVertex(gp_Pnt(-dx, p, 0.0));
        segments->AddVertex(gp_Pnt(dx, p, 0.0));
        segments->AddVertex(gp_Pnt(-dx, -p, 0.0));
        segments->AddVertex(gp_Pnt(dx, -p, 0.0));
    }
    for (int p : positionsX)
    {
        segments->AddVertex(gp_Pnt(p, -dy, 0.0));
        segments->AddVertex(gp_Pnt(p, dy, 0.0));
        segments->AddVertex(gp_Pnt(-p, -dy, 0.0));
        segments->AddVertex(gp_Pnt(-p, dy, 0.0));
    }
    return segments;
}

void ajouterGroupe(const Handle(Prs3d_Presentation)& presentation,
                   const Handle(Graphic3d_ArrayOfSegments)& segments,
                   const Quantity_Color& couleur, double largeur)
{
    if (segments.IsNull())
        return;

    Handle(Graphic3d_Group) groupe = presentation->NewGroup();
    groupe->SetGroupPrimitivesAspect(
        new Graphic3d_AspectLine3d(couleur, Aspect_TOL_SOLID, largeur));
    groupe->AddPrimitiveArray(segments);
}

// Un axe : un seul segment entre deux points.
void ajouterAxe(const Handle(Prs3d_Presentation)& presentation,
                const gp_Pnt& debut, const gp_Pnt& fin, const Quantity_Color& couleur)
{
    Handle(Graphic3d_ArrayOfSegments) segment = new Graphic3d_ArrayOfSegments(2);
    segment->AddVertex(debut);
    segment->AddVertex(fin);
    ajouterGroupe(presentation, segment, couleur, 2.0);
}

// Graduations : valeur en mm tous les « pas » le long des axes X et Y (texte de taille fixe à l'écran).
void ajouterGraduations(const Handle(Prs3d_Presentation)& presentation, int demiX, int demiY, int pas)
{
    if (pas <= 0)
        return;

    auto etiquettes = [&](const Quantity_Color& couleur, bool surX) {
        Handle(Prs3d_TextAspect) aspect = new Prs3d_TextAspect();
        aspect->SetColor(couleur);
        aspect->SetHeight(12.0);
        aspect->SetHorizontalJustification(Graphic3d_HTA_CENTER);
        aspect->SetVerticalJustification(Graphic3d_VTA_CENTER);

        Handle(Graphic3d_Group) groupe = presentation->NewGroup();
        groupe->SetGroupPrimitivesAspect(aspect->Aspect());
        const int demi = surX ? demiX : demiY;
        for (int p = -demi; p <= demi; p += pas)
        {
            if (p == 0)
                continue;
            const TCollection_ExtendedString texte(p);
            // Les nombres sont décalés de l'axe pour ne pas le recouvrir
            const gp_Pnt position = surX ? gp_Pnt(p, -3.5, 0.0) : gp_Pnt(-4.5, p, 0.0);
            Prs3d_Text::Draw(groupe, aspect, texte, position);
        }
    };
    etiquettes(Quantity_Color(0.95, 0.55, 0.55, Quantity_TOC_RGB), true);
    etiquettes(Quantity_Color(0.55, 0.90, 0.55, Quantity_TOC_RGB), false);
}

// Lignes au 1/10 de mm (hors multiples du mm) dans la fenêtre [cx±demi] x [cy±demi].
Handle(Graphic3d_ArrayOfSegments) lignesDixiemes(int cx, int cy, int demi, int demiX, int demiY)
{
    const int xMin = std::max(cx - demi, -demiX), xMax = std::min(cx + demi, demiX);
    const int yMin = std::max(cy - demi, -demiY), yMax = std::min(cy + demi, demiY);
    if (xMin >= xMax || yMin >= yMax)
        return Handle(Graphic3d_ArrayOfSegments)();

    const int nx = (xMax - xMin) * 9, ny = (yMax - yMin) * 9;
    Handle(Graphic3d_ArrayOfSegments) segments = new Graphic3d_ArrayOfSegments((nx + ny + 2) * 2);
    for (int k = yMin * 10; k <= yMax * 10; ++k) // parallèles à X
    {
        if (k % 10 == 0)
            continue;
        const double y = k / 10.0;
        segments->AddVertex(gp_Pnt(xMin, y, 0.0));
        segments->AddVertex(gp_Pnt(xMax, y, 0.0));
    }
    for (int k = xMin * 10; k <= xMax * 10; ++k) // parallèles à Y
    {
        if (k % 10 == 0)
            continue;
        const double x = k / 10.0;
        segments->AddVertex(gp_Pnt(x, yMin, 0.0));
        segments->AddVertex(gp_Pnt(x, yMax, 0.0));
    }
    return segments;
}

// Graduations fines le long des axes, dans la fenêtre : pas en dixièmes de mm.
void ajouterGraduationsFines(const Handle(Prs3d_Presentation)& presentation, int cx, int cy,
                             int demi, int demiX, int demiY, int pasDixiemes)
{
    auto etiquettes = [&](const Quantity_Color& couleur, bool surX) {
        Handle(Prs3d_TextAspect) aspect = new Prs3d_TextAspect();
        aspect->SetColor(couleur);
        aspect->SetHeight(11.0);
        aspect->SetHorizontalJustification(Graphic3d_HTA_CENTER);
        aspect->SetVerticalJustification(Graphic3d_VTA_CENTER);

        Handle(Graphic3d_Group) groupe = presentation->NewGroup();
        groupe->SetGroupPrimitivesAspect(aspect->Aspect());
        const int c = surX ? cx : cy;
        const int borne = surX ? demiX : demiY;
        const int debut = std::max(c - demi, -borne) * 10;
        const int fin = std::min(c + demi, borne) * 10;
        for (int k = (debut / pasDixiemes) * pasDixiemes; k <= fin; k += pasDixiemes)
        {
            if (k == 0 || k < debut)
                continue;
            if (k % 100 == 0) // multiples de 10 mm : déjà étiquetés
                continue;
            const double v = k / 10.0;
            char tampon[32];
            if (k % 10 == 0)
                snprintf(tampon, sizeof tampon, "%d", k / 10);
            else
                snprintf(tampon, sizeof tampon, "%.1f", v);
            const TCollection_ExtendedString texte(tampon);
            const gp_Pnt position = surX ? gp_Pnt(v, -0.9, 0.0) : gp_Pnt(-1.2, v, 0.0);
            Prs3d_Text::Draw(groupe, aspect, texte, position);
        }
    };
    etiquettes(Quantity_Color(0.95, 0.55, 0.55, Quantity_TOC_RGB), true);
    etiquettes(Quantity_Color(0.55, 0.90, 0.55, Quantity_TOC_RGB), false);
}

} // namespace

GrilleAxes::GrilleAxes(int demiTaille, int pasMineur, int pasMajeur)
    : m_demiX(demiTaille)
    , m_demiY(demiTaille)
    , m_pasMineur(pasMineur)
    , m_pasMajeur(pasMajeur)
{
}

void GrilleAxes::Compute(const Handle(PrsMgr_PresentationManager)&,
                         const Handle(Prs3d_Presentation)& presentation,
                         const Standard_Integer)
{
    // Lignes mineures (millimètre) : très discrètes pour ne pas gêner la lecture
    ajouterGroupe(presentation,
                  lignesQuadrillage(m_demiX, m_demiY, m_pasMineur, m_pasMajeur),
                  Quantity_Color(0.21, 0.24, 0.28, Quantity_TOC_RGB), 1.0);

    // Lignes majeures (tous les 10 mm)
    ajouterGroupe(presentation,
                  lignesQuadrillage(m_demiX, m_demiY, m_pasMajeur, 0),
                  Quantity_Color(0.36, 0.40, 0.46, Quantity_TOC_RGB), 1.0);

    // Graduations numérotées (mm) le long des axes X et Y
    ajouterGraduations(presentation, m_demiX, m_demiY, m_pasMajeur);

    // Détail au zoom : 0,1 mm (lignes + graduations) ou graduations au mm
    if (m_niveau >= 2)
    {
        ajouterGroupe(presentation, lignesDixiemes(m_cx, m_cy, m_demi, m_demiX, m_demiY),
                      Quantity_Color(0.10, 0.36, 0.42, Quantity_TOC_RGB), 1.0);
    }
    // Chiffres : uniquement les millimètres (pas de chiffres pour les dixièmes)
    if (m_niveau >= 1)
        ajouterGraduationsFines(presentation, m_cx, m_cy, m_demi, m_demiX, m_demiY, 10);

    // Axes : X rouge, Y vert, Z bleu
    const double dx = m_demiX, dy = m_demiY, dz = std::max(m_demiX, m_demiY);
    ajouterAxe(presentation, gp_Pnt(-dx, 0, 0), gp_Pnt(dx, 0, 0),
               Quantity_Color(0.90, 0.25, 0.25, Quantity_TOC_RGB));
    ajouterAxe(presentation, gp_Pnt(0, -dy, 0), gp_Pnt(0, dy, 0),
               Quantity_Color(0.30, 0.80, 0.30, Quantity_TOC_RGB));
    ajouterAxe(presentation, gp_Pnt(0, 0, -dz), gp_Pnt(0, 0, dz),
               Quantity_Color(0.30, 0.50, 1.00, Quantity_TOC_RGB));
}

bool GrilleAxes::definirTaille(int demiX, int demiY)
{
    // Multiples du pas majeur, pour que les lignes tombent juste ; bornés pour rester fluide
    auto arrondi = [this](int v) {
        const int pas = std::max(1, m_pasMajeur);
        v = std::max(v, pas);
        v = ((v + pas - 1) / pas) * pas;
        return std::min(v, 600);
    };
    demiX = arrondi(demiX);
    demiY = arrondi(demiY);
    if (demiX == m_demiX && demiY == m_demiY)
        return false;
    m_demiX = demiX;
    m_demiY = demiY;
    return true;
}

bool GrilleAxes::definirDetail(int niveau, int cx, int cy, int demi)
{
    if (niveau == 0)
        cx = cy = demi = 0;
    if (niveau == m_niveau && cx == m_cx && cy == m_cy && demi == m_demi)
        return false;
    m_niveau = niveau;
    m_cx = cx;
    m_cy = cy;
    m_demi = demi;
    return true;
}

void GrilleAxes::ComputeSelection(const Handle(SelectMgr_Selection)&, const Standard_Integer)
{
}
