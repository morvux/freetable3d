// Étirement de faces (presser-tirer) : aperçu en direct, calcul en fil séparé et affichage du résultat.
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


bool ViewerWidget::preparerEtirement(const Handle(SelectMgr_EntityOwner)& proprietaire)
{
    Handle(StdSelect_BRepOwner) brep = Handle(StdSelect_BRepOwner)::DownCast(proprietaire);
    if (brep.IsNull() || !brep->HasShape())
        return false;

    gp_Pnt point;
    gp_Vec normale;
    if (!modelisation::reperFacePlane(brep->Shape(), point, normale))
        return false; // seules les faces planes peuvent être étirées

    Handle(AIS_Shape) objet = Handle(AIS_Shape)::DownCast(brep->Selectable());
    if (objet.IsNull())
        return false;

    const int id = idPieceDe(objet);
    if (id == 0)
        return false;

    double s0 = 0.0;
    if (!parametreSurDroite(m_positionPression, point, normale, s0))
        return false;

    m_idEtire       = id;
    m_objetEtire    = objet;
    m_formeInitiale = objet->Shape();
    m_faceEtiree    = brep->Shape();
    m_pointFace     = point;
    m_normaleFace   = normale;
    m_s0            = s0;
    m_distance      = 0.0;
    m_distanceCalculee = 0.0;
    m_formeCalculee.Nullify();
    m_calculInchange  = false;
    m_calculInterrompu = false;
    m_calculEstApercu = false;
    m_terminaisonDifferee = false;
    m_affichageCalcule = false;
    retirerPrismeEtirement();
    return true;
}

void ViewerWidget::mettreAJourEtirement(const QPoint& ecran)
{
    double s = 0.0;
    if (!parametreSurDroite(ecran, m_pointFace, m_normaleFace, s))
        return;

    const double distance = aimanter(s - m_s0);
    if (distance == m_distance)
        return; // rien de neuf : on évite de recalculer la pièce

    // Une valeur de plus : un éventuel calcul en cours ne sert plus à rien.
    m_distance = distance;
    if (m_calculEtirementEnCours && !m_terminaisonDifferee && m_annulationEtirement)
        m_annulationEtirement->store(true);

    // Retour immédiat : on dessine seulement le prisme ajouté ou retiré, à côté de la pièce. Le
    // redessin est limité à environ 60 images par seconde ; la dernière valeur est toujours dessinée.
    if (!m_minuterieDessin)
    {
        m_minuterieDessin = new QTimer(this);
        m_minuterieDessin->setSingleShot(true);
        connect(m_minuterieDessin, &QTimer::timeout, this, [this]() {
            if (m_dessinEnAttente && !m_objetEtire.IsNull() && !m_terminaisonDifferee)
            {
                m_dessinEnAttente = false;
                afficherPrismeEtirement(m_distance);
                m_minuterieDessin->start(16);
            }
        });
    }
    if (m_minuterieDessin->isActive())
        m_dessinEnAttente = true;
    else
    {
        m_dessinEnAttente = false;
        afficherPrismeEtirement(distance);
        m_minuterieDessin->start(16);
    }
    annoncerGeste(tr("Étirement : %1 mm").arg(QString::number(distance, 'f', 2)));

    // La vraie pièce (fusion complète) est calculée quand la souris s'arrête un instant.
    if (!m_minuterieEtirement)
    {
        m_minuterieEtirement = new QTimer(this);
        m_minuterieEtirement->setSingleShot(true);
        connect(m_minuterieEtirement, &QTimer::timeout, this, [this]() {
            if (!m_objetEtire.IsNull() && !m_calculEtirementEnCours && !m_terminaisonDifferee
                && m_distance != m_distanceCalculee)
                lancerCalculEtirement();
        });
    }
    m_minuterieEtirement->start(120);
}

// Dessine le prisme que l'étirement ajouterait (distance > 0) ou retirerait (distance < 0), sans
// recalculer la pièce : c'est quasi instantané, même sur une pièce très chargée.
void ViewerWidget::afficherPrismeEtirement(double distance)
{
    if (m_objetEtire.IsNull())
        return;

    if (m_affichageCalcule)
    {
        // La pièce affichée est un ancien résultat : on revient à la pièce d'origine.
        m_objetEtire->SetShape(m_formeInitiale);
        m_contexte->Redisplay(m_objetEtire, false);
        m_affichageCalcule = false;
    }

    // La mesure suit tout de suite la face étirée (sans attendre le calcul de la pièce).
    suivreMesureApercu(distance);

    if (distance == 0.0)
    {
        retirerPrismeEtirement();
        m_contexte->UpdateCurrentViewer();
        return;
    }

    try
    {
        BRepPrimAPI_MakePrism prisme(m_faceEtiree, m_normaleFace.Multiplied(distance));
        const bool exterieur = distance > 0.0;
        if (!m_apercuPrisme.IsNull() && exterieur != m_prismeVersExterieur)
            retirerPrismeEtirement(); // matière et couleur changent selon le sens

        if (m_apercuPrisme.IsNull())
        {
            m_prismeVersExterieur = exterieur;
            m_apercuPrisme = new AIS_Shape(prisme.Shape());
            if (exterieur)
            {
                // Exactement le style des pièces (matière, couleur, arêtes sombres) : quand la vraie
                // pièce remplace le prisme, rien ne doit changer d'aspect.
                m_apercuPrisme->SetMaterial(Graphic3d_NameOfMaterial_Plastified);
                m_apercuPrisme->SetColor(Quantity_Color(0.62, 0.70, 0.80, Quantity_TOC_RGB));
            }
            else
            {
                // Matière qui va être retirée : rouge, translucide
                m_apercuPrisme->SetColor(Quantity_Color(0.9, 0.25, 0.2, Quantity_TOC_RGB));
                m_apercuPrisme->SetTransparency(0.45);
            }
            m_apercuPrisme->Attributes()->SetFaceBoundaryDraw(true);
            m_apercuPrisme->Attributes()->SetFaceBoundaryAspect(
                new Prs3d_LineAspect(Quantity_NOC_BLACK, Aspect_TOL_SOLID, 1.5));
            m_contexte->Display(m_apercuPrisme, AIS_Shaded, -1, false);
        }
        else
        {
            m_apercuPrisme->SetShape(prisme.Shape());
            m_contexte->Redisplay(m_apercuPrisme, false);
        }
        m_contexte->UpdateCurrentViewer();
    }
    catch (const Standard_Failure&)
    {
        retirerPrismeEtirement();
    }
}

void ViewerWidget::retirerPrismeEtirement()
{
    if (m_apercuPrisme.IsNull())
        return;
    m_contexte->Remove(m_apercuPrisme, false);
    m_apercuPrisme.Nullify();
}

// Lance, dans un fil séparé, le calcul de la pièce étirée de m_distance. Le fil ne touche à rien
// d'affiché : il travaille sur des copies et renvoie une forme indépendante, déjà maillée.
void ViewerWidget::lancerCalculEtirement()
{
    if (m_filEtirement.joinable())
        m_filEtirement.join(); // le fil précédent a fini (son résultat est déjà arrivé)

    m_calculEtirementEnCours = true;

    // Si le calcul traîne, on l'indique près du curseur : la pièce ne bouge pas, mais le logiciel
    // travaille (le message revient toutes les 0,4 s tant que le calcul dure).
    if (!m_minuterieLenteur)
    {
        m_minuterieLenteur = new QTimer(this);
        connect(m_minuterieLenteur, &QTimer::timeout, this, [this]() {
            if (!m_calculEtirementEnCours || m_objetEtire.IsNull())
            {
                m_minuterieLenteur->stop();
                return;
            }
            if (!m_lenteurAffichee)
            {
                m_lenteurAffichee = true;
                emit calculLent(true);
            }
        });
    }
    m_minuterieLenteur->start(400);

    const double distance = m_distance;
    const TopoDS_Shape forme = m_formeInitiale;
    const TopoDS_Shape face = m_faceEtiree;
    const bool apercu = !m_terminaisonDifferee; // geste terminé : calcul complet
    // Au relâchement, si l'aperçu de cette valeur vient d'être calculé, on ne refait pas la
    // fusion : on se contente de la nettoyer et de la vérifier.
    TopoDS_Shape base;
    if (!apercu && m_calculEstApercu && !m_calculInchange && !m_calculInterrompu && distance != 0.0
        && m_distanceCalculee == distance && !m_formeCalculee.IsNull())
        base = m_formeCalculee;
    auto annulation = std::make_shared<std::atomic<bool>>(false);
    m_annulationEtirement = annulation;
    QPointer<ViewerWidget> moi(this);

    m_filEtirement = std::thread([moi, annulation, forme, face, distance, apercu, base]() {
        auto resultat = std::make_shared<CalculEtirement>();
        resultat->distance = distance;
        resultat->apercu = apercu;
        resultat->forme = forme;
        try
        {
            bool interrompu = false;
            modelisation::journalEtirement("fil", "demarrage du calcul");
            const TopoDS_Shape nouvelle =
                base.IsNull() ? modelisation::etirerFace(forme, face, distance, apercu ? 6.0 : 30.0, &interrompu,
                                                         annulation.get(), apercu)
                              : modelisation::nettoyerEtirement(forme, base, &interrompu, annulation.get());
            resultat->interrompu = interrompu;
            if (interrompu || nouvelle.IsSame(forme))
            {
                resultat->inchange = true;
            }
            else if (!annulation->load())
            {
                // Copie indépendante (aucune face partagée avec ce qui est affiché), puis maillage
                // ici plutôt que dans la fenêtre principale, qui reste ainsi fluide.
                modelisation::journalEtirement("fil", "copie de la forme");
                BRepBuilderAPI_Copy copie(nouvelle, Standard_True, Standard_False);
                resultat->forme = copie.Shape();
                Bnd_Box boite;
                BRepBndLib::Add(resultat->forme, boite, Standard_False);
                if (!boite.IsVoid())
                {
                    double x0, y0, z0, x1, y1, z1;
                    boite.Get(x0, y0, z0, x1, y1, z1);
                    const double taille = std::max({x1 - x0, y1 - y0, z1 - z0});
                    modelisation::journalEtirement("fil", "maillage");
                    BRepMesh_IncrementalMesh maillage(resultat->forme, std::max(taille * 0.001, 1e-4),
                                                      Standard_False, 0.35, Standard_False);
                    modelisation::journalEtirement("fil", "maillage termine");
                }
            }
        }
        catch (...)
        {
            resultat->forme = forme;
            resultat->interrompu = true;
            resultat->inchange = true;
        }

        resultat->annule = annulation->load();
        if (moi)
            QMetaObject::invokeMethod(
                moi.data(), [moi, resultat]() { if (moi) moi->calculEtirementTermine(resultat); },
                Qt::QueuedConnection);
    });
}

// Dans la fenêtre principale : un calcul vient de finir.
void ViewerWidget::calculEtirementTermine(const std::shared_ptr<CalculEtirement>& resultat)
{
    m_calculEtirementEnCours = false;
    if (m_minuterieLenteur)
        m_minuterieLenteur->stop();
    if (m_lenteurAffichee)
    {
        m_lenteurAffichee = false;
        emit calculLent(false);
    }
    modelisation::journalEtirement("fenetre", "resultat recu");
    if (m_objetEtire.IsNull())
        return; // geste abandonné entre-temps

    // Résultat périmé (la souris a bougé) ou abandonné : on l'ignore ; le prisme affiché est déjà à
    // jour. Si le geste est terminé, c'est le calcul définitif qu'il faut (re)lancer.
    if (resultat->annule || (!m_terminaisonDifferee && resultat->distance != m_distance))
    {
        const bool minuterieActive = m_minuterieEtirement && m_minuterieEtirement->isActive();
        if (m_terminaisonDifferee || (resultat->distance != m_distance && !minuterieActive))
            lancerCalculEtirement();
        return;
    }

    // Aperçu trop long ou impossible pour cette valeur : on garde le prisme affiché (la pièce n'est
    // pas modifiée) et on prévient ; au relâchement, l'étirement ne sera pas appliqué.
    if (resultat->interrompu && !m_terminaisonDifferee)
    {
        m_distanceCalculee = resultat->distance;
        m_formeCalculee    = resultat->forme;
        m_calculInchange   = true;
        m_calculInterrompu = true;
        m_calculEstApercu  = true;
        emit messageApercu(tr("Calcul trop long ou impossible pour cette pièce avec cette valeur."));
        if (m_distance != m_distanceCalculee)
            lancerCalculEtirement();
        return;
    }

    m_distanceCalculee = resultat->distance;
    m_formeCalculee    = resultat->forme;
    m_calculInchange   = resultat->inchange;
    m_calculInterrompu = resultat->interrompu;
    m_calculEstApercu  = resultat->apercu;
    afficherEtirement();

    if (m_distance != m_distanceCalculee || (m_terminaisonDifferee && resultat->apercu))
        lancerCalculEtirement(); // la souris a bougé pendant le calcul, ou il faut le calcul définitif
    else if (m_terminaisonDifferee)
        finaliserEtirement();
    modelisation::journalEtirement("fenetre", "resultat affiche");
}

void ViewerWidget::arreterCalculEtirement()
{
    if (m_annulationEtirement)
        m_annulationEtirement->store(true);
    if (m_filEtirement.joinable())
        m_filEtirement.join();
    m_calculEtirementEnCours = false;
}

// Affiche le résultat du dernier calcul d'étirement (forme, mesure suivie, dimensions).
void ViewerWidget::afficherEtirement()
{
    const TopoDS_Shape nouvelle = m_formeCalculee;
    const double distance = m_distanceCalculee;
    if (m_calculInterrompu)
        emit messageApercu(tr("Calcul trop long ou impossible pour cette pièce avec cette valeur."));

    try
    {
        // Prisme retiré et pièce remplacée dans la même image (une seule mise à jour de la vue) :
        // sinon les deux se superposent un instant et les faces coïncidentes clignotent.
        retirerPrismeEtirement();
        m_objetEtire->SetShape(nouvelle);
        m_contexte->Redisplay(m_objetEtire, false);
        m_affichageCalcule = true;
        modelisation::journalEtirement("affichage", "forme redessinee");
    }
    catch (const Standard_Failure&)
    {
        // Forme impossible à afficher : on revient à la pièce d'origine
        m_calculInchange = true;
        m_formeCalculee = m_formeInitiale;
        m_objetEtire->SetShape(m_formeInitiale);
        m_contexte->Redisplay(m_objetEtire, true);
        emit messageApercu(tr("Étirement impossible avec cette valeur."));
        return;
    }

    // Mesure en cours : l'étirement est-il impossible (échec de l'opération, ou pièce écrasée au-delà
    // de son épaisseur) ? On ne touche pas à l'affichage de la pièce, on prévient seulement la mesure.
    bool impossible = false;
    if (!m_ancragesMesure.empty() && distance != 0.0)
    {
        try
        {
            bool vide = !TopExp_Explorer(nouvelle, TopAbs_FACE).More();
            if (!vide && TopExp_Explorer(nouvelle, TopAbs_SOLID).More())
            {
                GProp_GProps volume;
                BRepGProp::VolumeProperties(nouvelle, volume);
                vide = std::abs(volume.Mass()) < 1e-9;
            }
            impossible = vide || m_calculInchange;
        }
        catch (const Standard_Failure&)
        {
        }
    }
    suivreMesureEtirement(nouvelle, distance, impossible);
    m_contexte->UpdateCurrentViewer(); // la mesure (trait, repères, valeur) se met à jour en direct
    modelisation::journalEtirement("affichage", "mesure suivie");

    // Seules les boîtes englobantes sont nécessaires ici : inutile de calculer volume et aire de
    // la pièce entière à chaque image (c'est ce que fait modelisation::mesurer).
    auto boiteDe = [](const TopoDS_Shape& forme, std::array<double, 3>& etendues) {
        Bnd_Box boite;
        BRepBndLib::Add(forme, boite, Standard_False);
        if (boite.IsVoid())
            return false;
        double x0, y0, z0, x1, y1, z1;
        boite.Get(x0, y0, z0, x1, y1, z1);
        etendues = {x1 - x0, y1 - y0, z1 - z0};
        return true;
    };
    QString dimensions;
    std::array<double, 3> total{};
    if (boiteDe(m_objetEtire->Shape(), total))
        dimensions = tr("\nDimensions : %1 × %2 × %3 mm")
                         .arg(QString::number(total[0], 'f', 2),
                              QString::number(total[1], 'f', 2),
                              QString::number(total[2], 'f', 2));
    modelisation::journalEtirement("affichage", "dimensions calculees");
    // Dimensions de la face étirée : les deux plus grandes étendues de sa boîte englobante
    std::array<double, 3> e{};
    if (boiteDe(m_faceEtiree, e))
    {
        std::sort(e.begin(), e.end(), std::greater<double>());
        dimensions += tr("\nFace : %1 × %2 mm")
                          .arg(QString::number(e[0], 'f', 2), QString::number(e[1], 'f', 2));
    }
    annoncerGeste(tr("Étirement : %1 mm%2").arg(QString::number(distance, 'f', 2), dimensions));

}


void ViewerWidget::finaliserEtirement()
{
    m_terminaisonDifferee = false;
    emit apercuGeste(QString());
    if (m_minuterieEtirement)
        m_minuterieEtirement->stop();
    if (m_minuterieDessin)
        m_minuterieDessin->stop();
    m_dessinEnAttente = false;
    if (m_lenteurAffichee)
    {
        m_lenteurAffichee = false;
        emit calculLent(false);
    }
    retirerPrismeEtirement();
    m_affichageCalcule = false;
    const Handle(AIS_Shape) objet = m_objetEtire;
    m_objetEtire.Nullify();
    if (objet.IsNull())
        return;

    if (m_distanceCalculee != 0.0 && !m_calculInchange && !m_formeCalculee.IsNull())
    {
        // Les points mesurés décrivent déjà la forme étirée affichée : c'est elle la référence
        // pour les retrouver dans la pièce que le document va recevoir.
        if (m_formesMesure.count(m_idEtire) != 0)
            m_formesMesure[m_idEtire] = objet->Shape();
        if (m_mesurePerdueGeste) // un point mesuré a disparu, ou les deux se confondent
            annulerMesurePerdue(pointsMesureConfondus()
                                    ? tr("Mesure annulée : les deux points sont maintenant confondus.")
                                    : QString());
        modelisation::journalEtirement("fenetre", "application au document");
        emit etirementTermine(m_idEtire, m_faceEtiree, m_distanceCalculee, m_formeCalculee);
        modelisation::journalEtirement("fenetre", "document mis a jour");
    }
    else
    {
        objet->SetShape(m_formeInitiale);
        m_contexte->Redisplay(objet, true);
        if (m_distanceCalculee != 0.0)
            emit messageApercu(tr("Étirement non appliqué : calcul trop long ou impossible pour cette pièce."));
    }
}

// ---------------------------------------------------------------------------
// Événements Qt
// ---------------------------------------------------------------------------
