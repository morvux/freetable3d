#include "Modelisation.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>
#include <set>

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepOffset_Mode.hxx>
#include <GeomAbs_JoinType.hxx>
#include <TopTools_ListOfShape.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Circ.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepAlgoAPI_Defeaturing.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <ShapeFix_Shape.hxx>
#include <Message_ProgressIndicator.hxx>
#include <Message_ProgressRange.hxx>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <memory>
#include <cstring>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <string>
#include <unordered_map>
#include <BRepBuilderAPI_Copy.hxx>
#include <functional>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <BOPAlgo_GlueEnum.hxx>
#include <GProp_GProps.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_MapOfShape.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <memory>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepLib.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepGProp_Face.hxx>
#include <BRepTools.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <TopAbs_State.hxx>
#include <gp_Lin.hxx>
#include <gp_Pnt2d.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <Bnd_Box.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Builder.hxx>
#include <GProp_GProps.hxx>
#include <GeomAbs_CurveType.hxx>
#include <GeomAbs_SurfaceType.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <TCollection_AsciiString.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TDF_Label.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <StlAPI_Writer.hxx>

#include <TopAbs_Orientation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Circ.hxx>
#include <gp_Cylinder.hxx>
#include <gp_EulerSequence.hxx>
#include <gp_Sphere.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Dir.hxx>
#include <gp_GTrsf.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

namespace modelisation
{

TopoDS_Shape creerCube(double longueurX, double largeurY, double hauteurZ,
                       double x, double y, double z)
{
    BRepPrimAPI_MakeBox constructeur(gp_Pnt(x, y, z), longueurX, largeurY, hauteurZ);
    return constructeur.Shape();
}

TopoDS_Shape creerCylindre(double rayon, double hauteur,
                           double x, double y, double z)
{
    // Axe du cylindre : vertical (Z), base centrée en (x, y, z)
    const gp_Ax2 axe(gp_Pnt(x, y, z), gp_Dir(0.0, 0.0, 1.0));
    BRepPrimAPI_MakeCylinder constructeur(axe, rayon, hauteur);
    return constructeur.Shape();
}

TopoDS_Shape creerSphere(double rayon, double x, double y, double z)
{
    BRepPrimAPI_MakeSphere constructeur(gp_Pnt(x, y, z), rayon);
    return constructeur.Shape();
}

gp_Trsf matriceTransformation(const TopoDS_Shape& forme,
                              double dx, double dy, double dz,
                              double rotationX, double rotationY, double rotationZ)
{
    gp_Trsf total; // identité

    Bnd_Box boite;
    BRepBndLib::Add(forme, boite);
    if (boite.IsVoid())
        return total;

    double xmin, ymin, zmin, xmax, ymax, zmax;
    boite.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    const gp_Pnt centre((xmin + xmax) / 2.0, (ymin + ymax) / 2.0, (zmin + zmax) / 2.0);

    constexpr double pi = 3.14159265358979323846;
    auto tourner = [&](const gp_Dir& direction, double degres) {
        if (degres == 0.0)
            return;
        gp_Trsf rotation;
        rotation.SetRotation(gp_Ax1(centre, direction), degres * pi / 180.0);
        total = rotation.Multiplied(total); // la plus récente s'applique en dernier
    };
    tourner(gp_Dir(1.0, 0.0, 0.0), rotationX);
    tourner(gp_Dir(0.0, 1.0, 0.0), rotationY);
    tourner(gp_Dir(0.0, 0.0, 1.0), rotationZ);

    if (dx != 0.0 || dy != 0.0 || dz != 0.0)
    {
        gp_Trsf translation;
        translation.SetTranslation(gp_Vec(dx, dy, dz));
        total = translation.Multiplied(total);
    }
    return total;
}

bool genererParametrique(const Parametrique& parametres, TopoDS_Shape& forme)
{
    const Esquisse& e = parametres.esquisse;
    if (e.profils.empty() || std::abs(parametres.hauteur) < 1e-6)
        return false;

    try
    {
        const gp_Ax3 repere(e.origine, e.normale, e.axeU);
        auto point = [&repere](double u, double v) {
            return repere.Location().Translated(gp_Vec(repere.XDirection()) * u
                                                + gp_Vec(repere.YDirection()) * v);
        };

        std::vector<TopoDS_Shape> faces;
        for (const Profil& profil : e.profils)
        {
            TopoDS_Wire contour;
            const std::vector<double>& v = profil.v;

            if (profil.type == TypeProfil::Rectangle && v.size() >= 4 && v[2] > 1e-6 && v[3] > 1e-6)
            {
                BRepBuilderAPI_MakePolygon polygone(point(v[0], v[1]), point(v[0] + v[2], v[1]),
                                                    point(v[0] + v[2], v[1] + v[3]),
                                                    point(v[0], v[1] + v[3]), true);
                if (polygone.IsDone())
                    contour = polygone.Wire();
            }
            else if (profil.type == TypeProfil::Cercle && v.size() >= 3 && v[2] > 1e-6)
            {
                const gp_Circ cercle(gp_Ax2(point(v[0], v[1]), repere.Direction(), repere.XDirection()), v[2]);
                BRepBuilderAPI_MakeEdge arete(cercle);
                if (arete.IsDone())
                {
                    BRepBuilderAPI_MakeWire fil(arete.Edge());
                    if (fil.IsDone())
                        contour = fil.Wire();
                }
            }
            else if (profil.type == TypeProfil::Polygone && v.size() >= 6)
            {
                BRepBuilderAPI_MakePolygon polygone;
                for (std::size_t i = 0; i + 1 < v.size(); i += 2)
                    polygone.Add(point(v[i], v[i + 1]));
                polygone.Close();
                if (polygone.IsDone())
                    contour = polygone.Wire();
            }

            if (contour.IsNull())
                return false;
            BRepBuilderAPI_MakeFace face(contour, true);
            if (!face.IsDone())
                return false;
            faces.push_back(face.Face());
        }

        return extruderProfils(faces, gp_Vec(e.normale) * parametres.hauteur, forme);
    }
    catch (const Standard_Failure&)
    {
        return false;
    }
}

TopoDS_Shape transformer(const TopoDS_Shape& forme,
                         double dx, double dy, double dz,
                         double rotationX, double rotationY, double rotationZ)
{
    TopoDS_Shape resultat = forme;

    Bnd_Box boite;
    BRepBndLib::Add(forme, boite);
    if (boite.IsVoid())
        return resultat;

    double xmin, ymin, zmin, xmax, ymax, zmax;
    boite.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    const gp_Pnt centre((xmin + xmax) / 2.0, (ymin + ymax) / 2.0, (zmin + zmax) / 2.0);

    // Chaque étape produit une nouvelle copie de la forme.
    auto appliquer = [&resultat](const gp_Trsf& transformation) {
        BRepBuilderAPI_Transform operation(resultat, transformation, true);
        resultat = operation.Shape();
    };

    constexpr double pi = 3.14159265358979323846;
    auto tourner = [&](const gp_Dir& direction, double degres) {
        if (degres == 0.0)
            return;
        gp_Trsf rotation;
        rotation.SetRotation(gp_Ax1(centre, direction), degres * pi / 180.0);
        appliquer(rotation);
    };

    tourner(gp_Dir(1.0, 0.0, 0.0), rotationX);
    tourner(gp_Dir(0.0, 1.0, 0.0), rotationY);
    tourner(gp_Dir(0.0, 0.0, 1.0), rotationZ);

    if (dx != 0.0 || dy != 0.0 || dz != 0.0)
    {
        gp_Trsf translation;
        translation.SetTranslation(gp_Vec(dx, dy, dz));
        appliquer(translation);
    }

    return resultat;
}

bool reperFacePlane(const TopoDS_Shape& forme, gp_Pnt& point, gp_Vec& normaleSortante)
{
    if (forme.IsNull() || forme.ShapeType() != TopAbs_FACE)
        return false;

    const TopoDS_Face face = TopoDS::Face(forme);
    BRepAdaptor_Surface surface(face);
    if (surface.GetType() != GeomAbs_Plane)
        return false;

    // La normale du plan sous-jacent est celle de la face si elle est orientée
    // « FORWARD », et son opposé sinon : c'est ce qui donne le sens sortant.
    gp_Dir direction = surface.Plane().Axis().Direction();
    if (face.Orientation() == TopAbs_REVERSED)
        direction.Reverse();

    GProp_GProps proprietes;
    BRepGProp::SurfaceProperties(face, proprietes);

    point          = proprietes.CentreOfMass();
    normaleSortante = gp_Vec(direction);
    return true;
}

bool estFacePlane(const TopoDS_Shape& forme)
{
    gp_Pnt point;
    gp_Vec normale;
    return reperFacePlane(forme, point, normale);
}

// Messages de diagnostic (sortie d'erreur) si FREETABLE3D_DEBUG_ETIREMENT est définie,
// avec l'heure en millisecondes depuis le premier message.
void journalEtirement(const char* etape, const char* detail)
{
    static const bool actif = std::getenv("FREETABLE3D_DEBUG_ETIREMENT") != nullptr;
    if (!actif)
        return;
    static const auto t0 = std::chrono::steady_clock::now();
    const long ms = static_cast<long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    std::fprintf(stderr, "[etirement %8ld ms] %s : %s\n", ms, etape, detail);
}

namespace
{

// Indicateur d'avancement qui n'affiche rien mais demande l'arrêt de l'opération OpenCascade
// quand le délai accordé est dépassé.
// Fusionne les faces coplanaires, les arêtes contiguës portées par une même courbe (deux segments
// alignés bout à bout, deux arcs d'un même cercle...) et, si demandé, les B-splines successives.
// Une petite tolérance rattrape les écarts de quelques 1e-6 mm des pièces importées ou issues de
// nombreuses opérations, qui empêchent sinon cette fusion.
TopoDS_Shape unifierMemeDomaine(const TopoDS_Shape& forme, bool concatenerBSplines = true,
                                const TopTools_MapOfShape* aConserver = nullptr)
{
    // Tolérances par défaut d'OpenCascade (1e-7) : avec des tolérances plus larges, la fusion de
    // faces de ShapeUpgrade_UnifySameDomain s'est arrêtée net (SIGABRT dans IntUnifyFaces) sur une
    // pièce importée puis étirée plusieurs fois. Une erreur de ce genre ne peut pas être attrapée.
    //
    // En cas d'échec ou de résultat invalide, la forme d'origine est rendue telle quelle : une pièce
    // un peu moins « propre » vaut mieux qu'une exception ou une pièce abîmée. Une pièce déjà invalide
    // n'est pas nettoyée du tout : c'est là que la fusion de faces est la plus fragile.
    try
    {
        if (forme.IsNull() || !BRepCheck_Analyzer(forme).IsValid())
            return forme;
        ShapeUpgrade_UnifySameDomain nettoyage(forme, Standard_True, Standard_True, concatenerBSplines);
        // Nettoyage local : arêtes et sommets entourés uniquement de faces inchangées sont
        // « gardés », ce qui interdit toute fusion à cet endroit. Seule la zone modifiée est traitée.
        if (aConserver && aConserver->Extent() > 0)
            nettoyage.KeepShapes(*aConserver);
        nettoyage.Build();
        const TopoDS_Shape resultat = nettoyage.Shape();
        if (resultat.IsNull())
            return forme;
        if (!BRepCheck_Analyzer(resultat).IsValid())
            return forme;
        return resultat;
    }
    catch (const Standard_Failure&)
    {
        return forme;
    }
}

// Nombre d'opérations booléennes abandonnées qui tournent encore en arrière-plan.
std::atomic<int> g_calculsAbandonnes{0};

std::function<void()> g_rappelAttente;
std::thread::id       g_filRappel;

// Exécute `travail` dans un fil à part et attend sa fin au plus `delaiSec` secondes (ou jusqu'à ce que
// `annulation` passe à true). Retourne true si le travail a fini à temps. Sinon le fil est abandonné :
// il continue en arrière-plan, mais on lui demande de s'arrêter (drapeau `arretInterne`, que
// `travail` doit surveiller) et il ne touche plus à rien qui appartienne à l'appelant.
struct EtatCalcul
{
    std::mutex              verrou;
    std::condition_variable signal;
    bool                    fini = false;
    bool                    abandonne = false;
    bool                    plante = false; // le fil a fait une faute d'accès mémoire (contenue)
};

// État du calcul que le fil courant exécute (nul hors d'un calcul surveillé).
thread_local EtatCalcul* g_etatCourant = nullptr;

#ifdef _WIN32
// Une faute d'accès mémoire à l'intérieur d'OpenCascade (géométrie dégénérée, pièce « farfelue »)
// n'est pas une exception C++ : elle tuerait tout le logiciel. Si elle survient dans un fil de calcul
// surveillé, on note l'échec de ce calcul et on arrête seulement ce fil ; le logiciel continue.
LONG WINAPI gardeCalculs(EXCEPTION_POINTERS* info)
{
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || !g_etatCourant)
        return EXCEPTION_CONTINUE_SEARCH;

    EtatCalcul* etat = g_etatCourant;
    g_etatCourant = nullptr;
    {
        HMODULE module = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(info->ExceptionRecord->ExceptionAddress), &module);
        char nom[MAX_PATH] = "?";
        if (module)
            GetModuleFileNameA(module, nom, MAX_PATH);
        const char* court = std::strrchr(nom, '\\');
        std::fprintf(stderr, "[PLANTAGE CONTENU] faute d'acces memoire dans un calcul (%s + 0x%llx) : calcul abandonne\n",
                     court ? court + 1 : nom,
                     static_cast<unsigned long long>(static_cast<char*>(info->ExceptionRecord->ExceptionAddress)
                                                     - reinterpret_cast<char*>(module)));
    }
    bool etaitAbandonne = false;
    {
        std::lock_guard<std::mutex> garde(etat->verrou);
        etat->fini = true;
        etat->plante = true;
        etaitAbandonne = etat->abandonne;
    }
    etat->signal.notify_all();
    if (etaitAbandonne)
        --g_calculsAbandonnes;
    ExitThread(1);
    return EXCEPTION_CONTINUE_SEARCH; // jamais atteint
}
#endif

bool executerAbandonnable(std::function<void(const std::shared_ptr<std::atomic<bool>>&)> travail,
                          double delaiSec, const std::atomic<bool>* annulation)
{
    auto etat = std::make_shared<EtatCalcul>();
    auto arretInterne = std::make_shared<std::atomic<bool>>(false);

    std::thread([etat, arretInterne, travail]() {
        g_etatCourant = etat.get();
        try
        {
            travail(arretInterne);
        }
        catch (...)
        {
        }
        g_etatCourant = nullptr;
        bool etaitAbandonne = false;
        {
            std::lock_guard<std::mutex> garde(etat->verrou);
            etat->fini = true;
            etaitAbandonne = etat->abandonne;
        }
        etat->signal.notify_all();
        if (etaitAbandonne)
            --g_calculsAbandonnes;
    }).detach();

    const auto limite = std::chrono::steady_clock::now()
                        + std::chrono::milliseconds(static_cast<long long>(std::min(delaiSec, 1e6) * 1000.0));
    std::unique_lock<std::mutex> garde(etat->verrou);
    while (!etat->fini)
    {
        if (annulation && annulation->load())
            break;
        if (std::chrono::steady_clock::now() >= limite)
            break;
        etat->signal.wait_for(garde, std::chrono::milliseconds(30));
        if (g_rappelAttente && std::this_thread::get_id() == g_filRappel && !etat->fini)
        {
            garde.unlock();
            try { g_rappelAttente(); } catch (...) {}
            garde.lock();
        }
    }
    if (etat->fini)
        return !etat->plante; // un calcul planté (contenu) compte comme un échec, pas comme un abandon
    etat->abandonne = true;
    ++g_calculsAbandonnes;
    arretInterne->store(true);
    return false;
}

// Copie de travail de `resultat` + ensemble des arêtes/sommets à ne pas fusionner (ceux qui ne
// touchent que des faces déjà présentes dans `avant`). Si les faces inchangées ne sont pas
// reconnues (l'opération a tout recréé), l'ensemble reste vide : nettoyage complet, comme avant.
struct PreparationNettoyage
{
    TopoDS_Shape                         entree;
    std::shared_ptr<TopTools_MapOfShape> conserver = std::make_shared<TopTools_MapOfShape>();
    int                                  inchangees = 0;
    int                                  total = 0;
};

PreparationNettoyage preparerNettoyage(const TopoDS_Shape& resultat, const TopoDS_Shape* avant,
                                       bool planaireSeulement = false)
{
    PreparationNettoyage p;
    std::unique_ptr<BRepBuilderAPI_Copy> copie;
    try
    {
        copie.reset(new BRepBuilderAPI_Copy(resultat, Standard_True, Standard_False));
        p.entree = copie->Shape();
    }
    catch (const Standard_Failure&)
    {
        copie.reset();
        p.entree = resultat;
    }
    // Interrupteur de comparaison : FREETABLE3D_NETTOYAGE_COMPLET=1 désactive le mode local.
    const bool avecAvant = avant && !avant->IsNull() && !std::getenv("FREETABLE3D_NETTOYAGE_COMPLET");
    if (!avecAvant && !planaireSeulement)
        return p;
    try
    {
        TopTools_IndexedMapOfShape facesAvant, facesResultat;
        if (avecAvant)
        {
            TopExp::MapShapes(*avant, TopAbs_FACE, facesAvant);
            TopExp::MapShapes(resultat, TopAbs_FACE, facesResultat);
        }
        TopTools_MapOfShape inchangees; // faces de p.entree

        // Les booléennes recréent souvent toutes les faces (copies) : l'identité des faces ne suffit
        // pas. Une face est donc aussi reconnue « inchangée » si une face de la pièce d'origine a le
        // même type de surface et la même boîte englobante (au millième de mm).
        auto signature = [](const TopoDS_Shape& s) -> std::string {
            try
            {
                const TopoDS_Face f = TopoDS::Face(s);
                BRepAdaptor_Surface surface(f, Standard_False);
                Bnd_Box boite;
                BRepBndLib::Add(f, boite, Standard_False);
                if (boite.IsVoid())
                    return std::string();
                double v[6];
                boite.Get(v[0], v[1], v[2], v[3], v[4], v[5]);
                char tampon[160];
                std::snprintf(tampon, sizeof tampon, "%d|%lld|%lld|%lld|%lld|%lld|%lld",
                              static_cast<int>(surface.GetType()),
                              std::llround(v[0] * 1000.0), std::llround(v[1] * 1000.0),
                              std::llround(v[2] * 1000.0), std::llround(v[3] * 1000.0),
                              std::llround(v[4] * 1000.0), std::llround(v[5] * 1000.0));
                return std::string(tampon);
            }
            catch (const Standard_Failure&)
            {
                return std::string();
            }
        };
        std::unordered_map<std::string, int> signaturesAvant;
        for (int i = 1; i <= facesAvant.Extent(); ++i)
        {
            const std::string s = signature(facesAvant(i));
            if (!s.empty())
                ++signaturesAvant[s];
        }

        for (int i = 1; i <= facesResultat.Extent(); ++i)
        {
            const TopoDS_Shape& f = facesResultat(i);
            ++p.total;
            if (!facesAvant.Contains(f))
            {
                const std::string s = signature(f);
                auto it = s.empty() ? signaturesAvant.end() : signaturesAvant.find(s);
                if (it == signaturesAvant.end() || it->second <= 0)
                    continue;
                --it->second;
            }
            TopoDS_Shape fc = f;
            if (copie)
                fc = copie->ModifiedShape(f);
            if (fc.IsNull())
                continue;
            inchangees.Add(fc);
            ++p.inchangees;
        }
        // Mode local utile seulement si une partie (mais pas la totalité) des faces est inchangée.
        const bool localActif = avecAvant && p.inchangees > 0 && p.inchangees < p.total;
        if (!localActif && !planaireSeulement)
            return p; // rien à protéger, ou rien à nettoyer (le nettoyage complet reste inoffensif)

        // « Planaire seulement » (2e tentative) : on ne fusionne que des faces planes entre elles,
        // ce qui évite les surfaces complexes (B-splines...) qui font s'éterniser le nettoyage.
        auto nonPlane = [](const TopoDS_Shape& f) {
            try
            {
                return BRepAdaptor_Surface(TopoDS::Face(f), Standard_False).GetType() != GeomAbs_Plane;
            }
            catch (const Standard_Failure&)
            {
                return true;
            }
        };
        auto tout = [&](const TopTools_ListOfShape& faces) {
            if (planaireSeulement)
                for (const TopoDS_Shape& f : faces)
                    if (nonPlane(f))
                        return true;
            if (!localActif)
                return false;
            for (const TopoDS_Shape& f : faces)
                if (!inchangees.Contains(f))
                    return false;
            return true;
        };
        TopTools_IndexedDataMapOfShapeListOfShape aretes, sommets;
        TopExp::MapShapesAndAncestors(p.entree, TopAbs_EDGE, TopAbs_FACE, aretes);
        TopExp::MapShapesAndAncestors(p.entree, TopAbs_VERTEX, TopAbs_FACE, sommets);
        for (int i = 1; i <= aretes.Extent(); ++i)
            if (tout(aretes.FindFromIndex(i)))
                p.conserver->Add(aretes.FindKey(i));
        for (int i = 1; i <= sommets.Extent(); ++i)
            if (tout(sommets.FindFromIndex(i)))
                p.conserver->Add(sommets.FindKey(i));
    }
    catch (const Standard_Failure&)
    {
        p.conserver->Clear();
    }
    return p;
}

// Nettoyage en deux temps : d'abord local (zone modifiée seulement), puis, si ça s'éternise, une
// seconde tentative qui ne fusionne que les faces planes. `termine` est faux si tout a échoué ;
// `annule` est vrai si la demande d'annulation est arrivée (le résultat brut est alors rendu).
TopoDS_Shape nettoyerEnDeuxTemps(const TopoDS_Shape& resultat, const TopoDS_Shape* avant,
                                 const std::atomic<bool>* annulation, bool& termine, bool& annule)
{
    termine = false;
    annule = false;
    for (int essai = 0; essai < 2; ++essai)
    {
        if (g_calculsAbandonnes.load() >= 3)
            return resultat;
        auto prep = std::make_shared<PreparationNettoyage>(
            preparerNettoyage(resultat, avant, essai == 1));
        auto sortie = std::make_shared<TopoDS_Shape>();
        char detail[112];
        std::snprintf(detail, sizeof detail, "%s : %d faces inchangees sur %d",
                      essai == 0 ? "local" : "planaire seulement", prep->inchangees, prep->total);
        journalEtirement("nettoyage", detail);
        const bool fini = executerAbandonnable(
            [prep, sortie](const std::shared_ptr<std::atomic<bool>>&) {
                // Sans concaténation des B-splines : c'est elle qui coince le plus souvent.
                *sortie = unifierMemeDomaine(prep->entree, false, prep->conserver.get());
            },
            4.0, annulation);
        if (fini && !sortie->IsNull())
        {
            termine = true;
            return *sortie;
        }
        if (annulation && annulation->load())
        {
            annule = true;
            return resultat;
        }
        journalEtirement("nettoyage des faces", essai == 0 ? "abandonne, 2e tentative" : "abandonne (trop long)");
    }
    return resultat;
}

// Nettoyage des faces (UnifySameDomain) sous surveillance : non interruptible, il peut s'éterniser
// sur certaines pièces. Il travaille sur une copie, dans un fil que l'on abandonne après `delaiSec` ;
// dans ce cas la forme est rendue telle quelle (valide, avec quelques faces coplanaires non fusionnées).
TopoDS_Shape unifierSurveille(const TopoDS_Shape& forme, double /*delaiSec*/ = 8.0,
                              const TopoDS_Shape* avant = nullptr,
                              const std::atomic<bool>* annulation = nullptr)
{
    if (forme.IsNull())
        return forme;
    bool termine = false, annule = false;
    const TopoDS_Shape r = nettoyerEnDeuxTemps(forme, avant, annulation, termine, annule);
    return termine ? r : forme;
}

class ArretSurDelai : public Message_ProgressIndicator
{
public:
    ArretSurDelai(double secondes, const std::atomic<bool>* annulation)
        : m_fin(std::chrono::steady_clock::now()
                + std::chrono::milliseconds(static_cast<long long>(secondes * 1000.0)))
        , m_annulation(annulation)
    {
    }

    Standard_Boolean UserBreak() override
    {
        if (!m_depasse
            && (std::chrono::steady_clock::now() > m_fin || (m_annulation && m_annulation->load())))
            m_depasse = true;
        return m_depasse ? Standard_True : Standard_False;
    }

    bool depasse() const { return m_depasse; }

protected:
    void Show(const Message_ProgressScope&, const Standard_Boolean) override {}

private:
    std::chrono::steady_clock::time_point m_fin;
    const std::atomic<bool>*              m_annulation = nullptr;
    bool                                  m_depasse = false;
};

} // namespace

TopoDS_Shape etirerFace(const TopoDS_Shape& forme, const TopoDS_Shape& face, double distance,
                        double delaiMaxSec, bool* interrompu, const std::atomic<bool>* annulation,
                        bool apercu)
{
    if (interrompu)
        *interrompu = false;
    if (distance == 0.0)
        return forme;

    gp_Pnt point;
    gp_Vec normale;
    if (!reperFacePlane(face, point, normale))
        return forme;

    // On balaie la face sur la distance voulue pour obtenir un volume (prisme)...
    BRepPrimAPI_MakePrism prisme(face, normale.Multiplied(distance));
    if (!prisme.IsDone())
        return forme;

    // ... puis on l'ajoute à la pièce (étirement) ou on le retire (rentrée).
    // Les pièces importées ont souvent des faces décalées de quelques 1e-7 mm : une petite
    // tolérance floue évite les cas où l'opération s'éternise ou échoue.
    if (g_calculsAbandonnes.load() >= 3)
    {
        // Trop d'anciens calculs sont encore bloqués en arrière-plan : on n'en ajoute pas un autre.
        journalEtirement("refuse", "trop de calculs bloques en arriere-plan");
        if (interrompu)
            *interrompu = true;
        return forme;
    }

    journalEtirement("debut", distance > 0.0 ? "etirement" : "rentree");
    const double delai = delaiMaxSec > 0.0 ? delaiMaxSec : 1e9;

    struct Sortie
    {
        TopoDS_Shape resultat;
        bool         interrompu = false;
    };
    auto sortie = std::make_shared<Sortie>();
    const TopoDS_Shape formePrisme = prisme.Shape();

    // L'opération booléenne tourne dans un fil que l'on peut abandonner : OpenCascade ne regarde la
    // demande d'arrêt qu'à certains moments, et sur des faces tangentes il peut rester très longtemps
    // sans le faire. Le drapeau d'arrêt appartient au calcul lui-même (il survit à cette fonction).
    const bool termine = executerAbandonnable(
        [sortie, forme, formePrisme, distance, delai](const std::shared_ptr<std::atomic<bool>>& arretInterne) {
            Handle(ArretSurDelai) arret = new ArretSurDelai(delai, arretInterne.get());
            constexpr double flou = 1e-6;
            TopoDS_Shape     resultat;
            try
            {
                if (distance > 0.0)
                {
                    // 1) Essai « collage » : en étirant vers l'extérieur, le prisme ne touche normalement
                    // la pièce que par la face de départ (commune aux deux). Ce mode est bien plus
                    // rapide et robuste que la fusion générale sur les faces tangentes aux arrondis, ou
                    // séparées de quelques centièmes de mm. On ne l'accepte que si le volume obtenu est
                    // exactement celui attendu (pièce + prisme) ; sinon on passe à la fusion générale.
                    try
                    {
                        BRepAlgoAPI_Fuse     collage;
                        TopTools_ListOfShape arguments, outils;
                        arguments.Append(forme);
                        outils.Append(formePrisme);
                        collage.SetArguments(arguments);
                        collage.SetTools(outils);
                        collage.SetGlue(BOPAlgo_GlueShift);
                        collage.SetNonDestructive(Standard_True);
                        collage.Build(arret->Start());
                        if (arret->depasse())
                        {
                            sortie->interrompu = true;
                            return;
                        }
                        if (collage.IsDone() && !collage.Shape().IsNull())
                        {
                            GProp_GProps vForme, vPrisme, vResultat;
                            BRepGProp::VolumeProperties(forme, vForme);
                            BRepGProp::VolumeProperties(formePrisme, vPrisme);
                            BRepGProp::VolumeProperties(collage.Shape(), vResultat);
                            const double attendu = std::abs(vForme.Mass()) + std::abs(vPrisme.Mass());
                            if (attendu > 0.0
                                && std::abs(std::abs(vResultat.Mass()) - attendu) <= 1e-6 * attendu)
                                resultat = collage.Shape();
                        }
                    }
                    catch (const Standard_Failure&)
                    {
                        resultat.Nullify();
                    }
                    journalEtirement("collage", resultat.IsNull() ? "refuse" : "accepte");
                }

                if (distance > 0.0 && resultat.IsNull())
                {
                    BRepAlgoAPI_Fuse     operation;
                    TopTools_ListOfShape arguments, outils;
                    arguments.Append(forme);
                    outils.Append(formePrisme);
                    operation.SetArguments(arguments);
                    operation.SetTools(outils);
                    operation.SetFuzzyValue(flou);
                    operation.SetNonDestructive(Standard_True); // ne touche pas aux formes d'origine
                    operation.Build(arret->Start());
                    if (arret->depasse())
                    {
                        sortie->interrompu = true;
                        return;
                    }
                    if (!operation.IsDone())
                        return;
                    resultat = operation.Shape();
                }
                else if (distance < 0.0)
                {
                    BRepAlgoAPI_Cut      operation;
                    TopTools_ListOfShape arguments, outils;
                    arguments.Append(forme);
                    outils.Append(formePrisme);
                    operation.SetArguments(arguments);
                    operation.SetTools(outils);
                    operation.SetFuzzyValue(flou);
                    operation.SetNonDestructive(Standard_True);
                    operation.Build(arret->Start());
                    if (arret->depasse())
                    {
                        sortie->interrompu = true;
                        return;
                    }
                    if (!operation.IsDone())
                        return;
                    resultat = operation.Shape();
                }
            }
            catch (const Standard_Failure&)
            {
                return;
            }
            sortie->resultat = resultat;
        },
        delai, annulation);

    if (!termine)
    {
        journalEtirement("operation booleenne", "abandonnee (trop longue ou annulee)");
        if (interrompu)
            *interrompu = true;
        return forme;
    }
    if (sortie->interrompu)
    {
        if (interrompu)
            *interrompu = true;
        return forme;
    }
    const TopoDS_Shape resultat = sortie->resultat;
    if (resultat.IsNull())
        return forme;
    if (apercu)
    {
        journalEtirement("apercu", "sans nettoyage");
        return resultat;
    }

    return nettoyerEtirement(forme, resultat, interrompu, annulation);
}

// Deuxième moitié de l'étirement : fusion des faces coplanaires et vérification du résultat brut
// de l'opération booléenne. Séparée pour pouvoir la refaire seule sur un aperçu déjà calculé.
void activerProtectionCalculs()
{
#ifdef _WIN32
    static bool fait = false;
    if (!fait)
    {
        fait = true;
        AddVectoredExceptionHandler(1, gardeCalculs);
    }
#endif
}

void definirRappelAttente(std::function<void()> rappel)
{
    g_rappelAttente = std::move(rappel);
    g_filRappel = std::this_thread::get_id();
}

TopoDS_Shape nettoyerEtirement(const TopoDS_Shape& forme, const TopoDS_Shape& resultat, bool* interrompu,
                               const std::atomic<bool>* annulation)
{
    if (resultat.IsNull())
        return forme;
    journalEtirement("operation booleenne", "terminee");
    // Fusionne les faces coplanaires créées par l'opération : un cube étiré
    // reste un pavé à six faces.
    TopoDS_Shape final = resultat;
    {
        // Le nettoyage (UnifySameDomain) n'est pas interruptible et peut s'éterniser sur certaines
        // pièces. Il travaille donc dans un fil à part, sur une copie, et on ne l'attend que quelques
        // secondes : au-delà, on garde le résultat de l'opération booléenne tel quel (valide, mais avec
        // quelques faces coplanaires non fusionnées). Il est de plus LOCAL : les faces déjà présentes
        // dans la pièce d'origine ne sont pas retraitées, seule la zone modifiée est nettoyée.
        bool termine = false, annule = false;
        const TopoDS_Shape nettoye = nettoyerEnDeuxTemps(resultat, &forme, annulation, termine, annule);
        if (annule)
        {
            if (interrompu)
                *interrompu = true;
            return forme;
        }
        if (termine)
            final = nettoye;
    }

    journalEtirement("nettoyage des faces", "termine");
    // Garde-fou : une pièce devenue géométriquement invalide (après de nombreuses modifications,
    // par exemple) ferait échouer ou planter les opérations suivantes et l'affichage. On tente une
    // réparation ; sinon on refuse l'étirement et on garde la pièce telle qu'elle était.
    try
    {
        if (!BRepCheck_Analyzer(final).IsValid() && BRepCheck_Analyzer(forme).IsValid())
        {
            ShapeFix_Shape reparation(final);
            reparation.Perform();
            final = reparation.Shape();
            if (!BRepCheck_Analyzer(final).IsValid())
                return forme;
        }
    }
    catch (const Standard_Failure&)
    {
        return forme;
    }
    journalEtirement("verification", "terminee");
    return final;
}

TopoDS_Shape poserSurPlateau(const TopoDS_Shape& forme)
{
    // useTriangulation = false : on mesure la vraie géométrie, pas un éventuel maillage STL
    Bnd_Box boite;
    BRepBndLib::Add(forme, boite, false);
    if (boite.IsVoid())
        return forme;

    double xmin, ymin, zmin, xmax, ymax, zmax;
    boite.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    if (std::abs(zmin) < 1e-9)
        return forme;

    gp_Trsf translation;
    translation.SetTranslation(gp_Vec(0.0, 0.0, -zmin));
    BRepBuilderAPI_Transform operation(forme, translation, true);
    return operation.Shape();
}

gp_Trsf translationVersPlateau(const std::vector<TopoDS_Shape>& formes)
{
    double xmin = 1e300, ymin = 1e300, zmin = 1e300, xmax = -1e300, ymax = -1e300;
    bool   valide = false;
    for (const TopoDS_Shape& forme : formes)
    {
        const Mesures m = mesurer(forme);
        if (!m.boiteValide)
            continue;
        valide = true;
        xmin = std::min(xmin, m.xmin);
        xmax = std::max(xmax, m.xmax);
        ymin = std::min(ymin, m.ymin);
        ymax = std::max(ymax, m.ymax);
        zmin = std::min(zmin, m.zmin);
    }
    gp_Trsf t;
    if (valide)
        t.SetTranslation(gp_Vec(-(xmin + xmax) / 2.0, -(ymin + ymax) / 2.0, -zmin));
    return t;
}

namespace
{

// Rotation (axe, angle) qui amène la normale sur la direction « vers le bas » (0, 0, -1).
// Retourne false si la normale pointe déjà vers le bas.
bool rotationVersLeBas(const gp_Vec& normale, gp_Vec& axe, double& angle)
{
    const gp_Vec bas(0.0, 0.0, -1.0);

    const gp_Vec produit = normale.Crossed(bas);
    if (produit.Magnitude() > 1e-9)
    {
        axe   = produit;
        angle = normale.Angle(bas);
        return true;
    }

    if (normale.Dot(bas) < 0.0)
    {
        // Face dirigée vers le haut : demi-tour autour de l'axe X
        axe   = gp_Vec(1.0, 0.0, 0.0);
        angle = 3.14159265358979323846;
        return true;
    }

    return false;
}

} // namespace

TopoDS_Shape poserFaceAPlat(const TopoDS_Shape& forme, const TopoDS_Shape& face)
{
    gp_Pnt point;
    gp_Vec normale;
    if (!reperFacePlane(face, point, normale))
        return forme;

    TopoDS_Shape resultat = forme;

    gp_Vec axe;
    double angle = 0.0;
    if (rotationVersLeBas(normale, axe, angle))
    {
        gp_Trsf rotation;
        rotation.SetRotation(gp_Ax1(point, gp_Dir(axe)), angle);
        BRepBuilderAPI_Transform operation(resultat, rotation, true);
        resultat = operation.Shape();
    }

    return poserSurPlateau(resultat);
}

gp_Quaternion rotationPoserFaceAPlat(const TopoDS_Shape& face)
{
    gp_Pnt point;
    gp_Vec normale;
    if (!reperFacePlane(face, point, normale))
        return gp_Quaternion();

    gp_Vec axe;
    double angle = 0.0;
    if (!rotationVersLeBas(normale, axe, angle))
        return gp_Quaternion();

    return gp_Quaternion(axe, angle);
}

gp_Quaternion quaternionRotation(double rx, double ry, double rz)
{
    constexpr double versRadians = 3.14159265358979323846 / 180.0;
    const gp_Quaternion autourDeX(gp_Vec(1.0, 0.0, 0.0), rx * versRadians);
    const gp_Quaternion autourDeY(gp_Vec(0.0, 1.0, 0.0), ry * versRadians);
    const gp_Quaternion autourDeZ(gp_Vec(0.0, 0.0, 1.0), rz * versRadians);

    // Produit « Z * Y * X » : la rotation autour de X est appliquée en premier.
    return autourDeZ.Multiplied(autourDeY).Multiplied(autourDeX);
}

void anglesEuler(const gp_Quaternion& rotation, double& rx, double& ry, double& rz)
{
    double alpha = 0.0, beta = 0.0, gamma = 0.0;
    rotation.GetEulerAngles(gp_Extrinsic_XYZ, alpha, beta, gamma);

    constexpr double versDegres = 180.0 / 3.14159265358979323846;
    rx = alpha * versDegres;
    ry = beta * versDegres;
    rz = gamma * versDegres;
}

Mesures mesurer(const TopoDS_Shape& forme)
{
    Mesures mesures;
    if (forme.IsNull())
        return mesures;

    mesures.type = forme.ShapeType();

    // useTriangulation = false : on mesure la vraie géométrie, pas un éventuel maillage STL
    Bnd_Box boite;
    BRepBndLib::Add(forme, boite, false);
    if (!boite.IsVoid())
    {
        boite.Get(mesures.xmin, mesures.ymin, mesures.zmin,
                  mesures.xmax, mesures.ymax, mesures.zmax);
        mesures.boiteValide = true;
    }

    GProp_GProps proprietes;
    switch (mesures.type)
    {
    case TopAbs_FACE:
    {
        BRepGProp::SurfaceProperties(forme, proprietes);
        mesures.aire = proprietes.Mass();

        gp_Pnt point;
        gp_Vec normale;
        if (reperFacePlane(forme, point, normale))
        {
            mesures.aDirection = true;
            mesures.direction  = normale;
        }
        else
        {
            BRepAdaptor_Surface surface(TopoDS::Face(forme));
            if (surface.GetType() == GeomAbs_Cylinder)
                mesures.diametres.push_back(2.0 * surface.Cylinder().Radius());
            else if (surface.GetType() == GeomAbs_Sphere)
                mesures.diametres.push_back(2.0 * surface.Sphere().Radius());
        }
        break;
    }

    case TopAbs_EDGE:
    {
        BRepGProp::LinearProperties(forme, proprietes);
        mesures.longueur = proprietes.Mass();

        BRepAdaptor_Curve courbe(TopoDS::Edge(forme));
        if (courbe.GetType() == GeomAbs_Circle)
        {
            mesures.diametres.push_back(2.0 * courbe.Circle().Radius());
        }
        else if (courbe.GetType() == GeomAbs_Line)
        {
            const gp_Pnt debut = courbe.Value(courbe.FirstParameter());
            const gp_Pnt fin   = courbe.Value(courbe.LastParameter());
            const gp_Vec direction(debut, fin);
            if (direction.Magnitude() > 1e-9)
            {
                mesures.aDirection = true;
                mesures.direction  = direction.Normalized();
            }
        }
        break;
    }

    default:
    {
        BRepGProp::VolumeProperties(forme, proprietes);
        mesures.volume = proprietes.Mass();

        GProp_GProps surfaces;
        BRepGProp::SurfaceProperties(forme, surfaces);
        mesures.aire = surfaces.Mass();

        // Diamètres des surfaces cylindriques et sphériques de la pièce
        std::set<long> dejaVus;
        for (TopExp_Explorer faces(forme, TopAbs_FACE); faces.More(); faces.Next())
        {
            BRepAdaptor_Surface surface(TopoDS::Face(faces.Current()));

            double diametre = 0.0;
            if (surface.GetType() == GeomAbs_Cylinder)
                diametre = 2.0 * surface.Cylinder().Radius();
            else if (surface.GetType() == GeomAbs_Sphere)
                diametre = 2.0 * surface.Sphere().Radius();
            else
                continue;

            if (dejaVus.insert(std::lround(diametre * 100.0)).second)
                mesures.diametres.push_back(diametre);
        }
        break;
    }
    }

    return mesures;
}

TopoDS_Shape assembler(const std::vector<TopoDS_Shape>& formes)
{
    if (formes.size() == 1)
        return formes.front();

    BRep_Builder constructeur;
    TopoDS_Compound composite;
    constructeur.MakeCompound(composite);
    for (const TopoDS_Shape& forme : formes)
        constructeur.Add(composite, forme);
    return composite;
}

bool exporterSTL(const TopoDS_Shape& forme, const std::string& chemin,
                 double deflexion)
{
    if (forme.IsNull())
        return false;

    // L'export STL a besoin d'une triangulation de la surface.
    // Déflexion linéaire en mm (écart maximal entre la surface réelle et les triangles)
    // et déflexion angulaire de 0,2 rad (~11°) pour bien arrondir les courbes.
    BRepMesh_IncrementalMesh maillage(forme, deflexion, false, 0.2, true);

    StlAPI_Writer ecrivain;
    return ecrivain.Write(forme, chemin.c_str());
}

namespace
{

// Export simple (sans noms) : un objet par forme. Sert de repli.
bool exporterSTEPSansNoms(const std::vector<TopoDS_Shape>& formes, const std::string& chemin)
{
    STEPControl_Writer ecrivain;
    int                nb = 0;
    for (const TopoDS_Shape& forme : formes)
    {
        if (forme.IsNull())
            continue;
        if (ecrivain.Transfer(forme, STEPControl_AsIs) != IFSelect_RetDone)
            return false;
        ++nb;
    }
    if (nb == 0)
        return false;
    return ecrivain.Write(chemin.c_str()) == IFSelect_RetDone;
}

} // namespace

bool exporterSTEP(const std::vector<TopoDS_Shape>& formes, const std::vector<std::string>& noms,
                  const std::string& chemin)
{
    if (formes.empty())
        return false;

    // Avec les noms des pièces : document XDE (structure de produits STEP).
    try
    {
        Handle(XCAFApp_Application) application = XCAFApp_Application::GetApplication();
        Handle(TDocStd_Document)    document;
        application->NewDocument("MDTV-XCAF", document);
        if (!document.IsNull())
        {
            Handle(XCAFDoc_ShapeTool) outil = XCAFDoc_DocumentTool::ShapeTool(document->Main());
            int                       nb = 0;
            for (std::size_t i = 0; i < formes.size(); ++i)
            {
                if (formes[i].IsNull())
                    continue;
                const TDF_Label etiquette = outil->AddShape(formes[i], Standard_False);
                if (i < noms.size() && !noms[i].empty())
                    TDataStd_Name::Set(etiquette, TCollection_ExtendedString(noms[i].c_str(), Standard_True));
                ++nb;
            }
            if (nb > 0)
            {
                STEPCAFControl_Writer ecrivain;
                ecrivain.SetNameMode(Standard_True);
                if (ecrivain.Transfer(document, STEPControl_AsIs)
                    && ecrivain.Write(chemin.c_str()) == IFSelect_RetDone)
                {
                    application->Close(document);
                    return true;
                }
            }
            application->Close(document);
        }
    }
    catch (const Standard_Failure&)
    {
    }

    // Repli : export sans les noms
    try
    {
        return exporterSTEPSansNoms(formes, chemin);
    }
    catch (const Standard_Failure&)
    {
        return false;
    }
}

namespace
{

// Éclate récursivement les assemblages (compound) en pièces : chaque solide devient une pièce.
// Une forme qui n'est pas un solide (coque, face...) est gardée telle quelle.
void eclaterEnPieces(const TopoDS_Shape& forme, std::vector<TopoDS_Shape>& pieces)
{
    if (forme.IsNull())
        return;
    switch (forme.ShapeType())
    {
    case TopAbs_COMPOUND:
    case TopAbs_COMPSOLID:
        for (TopoDS_Iterator it(forme); it.More(); it.Next())
            eclaterEnPieces(it.Value(), pieces);
        break;
    default:
    {
        // Normalisation : copie complète de la géométrie (position intégrée aux formes, plus de
        // décalage de repère hérité du fichier). Comme pour une pièce modifiée à la main, c'est ce
        // qui rend la pièce sélectionnable et manipulable à la souris. En cas d'échec, on garde l'original.
        TopoDS_Shape propre = forme;
        try
        {
            BRepBuilderAPI_Transform copie(forme, gp_Trsf(), true);
            if (copie.IsDone() && !copie.Shape().IsNull())
                propre = copie.Shape();
        }
        catch (const Standard_Failure&)
        {
        }
        // Un solide lu depuis un fichier peut être orienté « à l'envers » (faces tournées vers
        // l'intérieur) : on le remet à l'endroit, sinon le calcul de sélection peut échouer.
        if (propre.ShapeType() == TopAbs_SOLID)
        {
            try
            {
                TopoDS_Solid solide = TopoDS::Solid(propre);
                if (BRepLib::OrientClosedSolid(solide))
                    propre = solide;
            }
            catch (const Standard_Failure&)
            {
            }
        }
        pieces.push_back(propre);
        break;
    }
    }
}

} // namespace

TopoDS_Shape reconstruireRond(const TopoDS_Shape& forme);

namespace
{

std::string nomDeEtiquette(const TDF_Label& etiquette)
{
    Handle(TDataStd_Name) nom;
    if (etiquette.IsNull() || !etiquette.FindAttribute(TDataStd_Name::GetID(), nom))
        return std::string();
    // Conversion UTF-16 -> UTF-8 (accents conservés)
    const TCollection_AsciiString ascii(nom->Get());
    return std::string(ascii.ToCString());
}

// Parcourt un assemblage XDE : une pièce (forme + nom) par composant.
void collecterPieces(const Handle(XCAFDoc_ShapeTool)& outil, const TDF_Label& etiquette,
                     const std::string& nomParent,
                     std::vector<std::pair<TopoDS_Shape, std::string>>& feuilles)
{
    std::string nom = nomDeEtiquette(etiquette);
    TDF_Label   reference;
    if (nom.empty() && XCAFDoc_ShapeTool::IsReference(etiquette)
        && XCAFDoc_ShapeTool::GetReferredShape(etiquette, reference))
        nom = nomDeEtiquette(reference);
    if (nom.empty())
        nom = nomParent;

    if (XCAFDoc_ShapeTool::IsAssembly(etiquette))
    {
        TDF_LabelSequence composants;
        XCAFDoc_ShapeTool::GetComponents(etiquette, composants);
        for (Standard_Integer i = 1; i <= composants.Length(); ++i)
            collecterPieces(outil, composants.Value(i), nom, feuilles);
        return;
    }
    const TopoDS_Shape forme = XCAFDoc_ShapeTool::GetShape(etiquette);
    if (!forme.IsNull())
        feuilles.emplace_back(forme, nom);
}

} // namespace

bool importerSTEP(const std::string& chemin, std::vector<PieceImportee>& pieces)
{
    pieces.clear();

    // 1) Lecture avec les noms (document XDE)
    std::vector<std::pair<TopoDS_Shape, std::string>> feuilles;
    try
    {
        Handle(XCAFApp_Application) application = XCAFApp_Application::GetApplication();
        Handle(TDocStd_Document)    document;
        application->NewDocument("MDTV-XCAF", document);
        if (!document.IsNull())
        {
            STEPCAFControl_Reader lecteur;
            lecteur.SetNameMode(Standard_True);
            if (lecteur.ReadFile(chemin.c_str()) == IFSelect_RetDone && lecteur.Transfer(document))
            {
                Handle(XCAFDoc_ShapeTool) outil = XCAFDoc_DocumentTool::ShapeTool(document->Main());
                TDF_LabelSequence         libres;
                outil->GetFreeShapes(libres);
                for (Standard_Integer i = 1; i <= libres.Length(); ++i)
                    collecterPieces(outil, libres.Value(i), std::string(), feuilles);
            }
            application->Close(document);
        }
    }
    catch (const Standard_Failure&)
    {
        feuilles.clear();
    }

    // 2) Repli : lecture simple, sans noms
    if (feuilles.empty())
    {
        try
        {
            STEPControl_Reader lecteur;
            if (lecteur.ReadFile(chemin.c_str()) != IFSelect_RetDone || lecteur.TransferRoots() <= 0)
                return false;
            for (int i = 1; i <= lecteur.NbShapes(); ++i)
                feuilles.emplace_back(lecteur.Shape(i), std::string());
        }
        catch (const Standard_Failure&)
        {
            return false;
        }
    }

    // Une forme du fichier peut contenir plusieurs solides : on les éclate, et on les numérote
    // à partir du nom d'origine (« Nom 1 », « Nom 2 »...).
    for (const auto& feuille : feuilles)
    {
        std::vector<TopoDS_Shape> morceaux;
        try
        {
            eclaterEnPieces(feuille.first, morceaux);
        }
        catch (const Standard_Failure&)
        {
            continue;
        }
        for (std::size_t k = 0; k < morceaux.size(); ++k)
        {
            PieceImportee piece;
            piece.forme = reconstruireRond(morceaux[k]);
            piece.nom   = feuille.second;
            if (!piece.nom.empty() && morceaux.size() > 1)
                piece.nom += " " + std::to_string(k + 1);
            pieces.push_back(piece);
        }
    }
    return !pieces.empty();
}

namespace
{

struct Rond
{
    bool   sphere = false;
    bool   cylindre = false;
    double rayon = 0.0;
    gp_Pnt centre;       // sphère : centre ; cylindre : centre de la base
    gp_Dir axe{0.0, 0.0, 1.0};
    double hauteur = 0.0;
};

// Reconnaît une sphère seule ou un cylindre droit seul.
Rond analyserRond(const TopoDS_Shape& forme)
{
    Rond r;
    int nbFaces = 0;
    int nbPlans = 0;
    bool aCylindre = false;
    bool aSphere = false;
    gp_Cylinder cylindre;
    gp_Sphere sphere;
    std::vector<TopoDS_Shape> plans;

    for (TopExp_Explorer ex(forme, TopAbs_FACE); ex.More(); ex.Next())
    {
        ++nbFaces;
        BRepAdaptor_Surface surface(TopoDS::Face(ex.Current()));
        switch (surface.GetType())
        {
        case GeomAbs_Plane:    ++nbPlans; plans.push_back(ex.Current()); break;
        case GeomAbs_Cylinder: aCylindre = true; cylindre = surface.Cylinder(); break;
        case GeomAbs_Sphere:   aSphere = true; sphere = surface.Sphere(); break;
        default: return r;
        }
    }

    if (nbFaces == 1 && aSphere)
    {
        r.sphere = true;
        r.rayon  = sphere.Radius();
        r.centre = sphere.Location();
    }
    else if (nbFaces == 3 && aCylindre && nbPlans == 2)
    {
        const gp_Ax1 ax = cylindre.Axis();
        double tmin = 1e300, tmax = -1e300;
        for (const TopoDS_Shape& plan : plans)
        {
            gp_Pnt p;
            gp_Vec n;
            if (!reperFacePlane(plan, p, n))
                return r;
            const double t = gp_Vec(ax.Location(), p).Dot(gp_Vec(ax.Direction()));
            tmin = std::min(tmin, t);
            tmax = std::max(tmax, t);
        }
        if (tmax - tmin < 1e-9)
            return r;
        r.cylindre = true;
        r.rayon    = cylindre.Radius();
        r.axe      = ax.Direction();
        r.centre   = ax.Location().Translated(gp_Vec(ax.Direction()) * tmin);
        r.hauteur  = tmax - tmin;
    }
    return r;
}

} // namespace

bool diametreModifiable(const TopoDS_Shape& forme)
{
    const Rond r = analyserRond(forme);
    return r.sphere || r.cylindre;
}

TopoDS_Shape reconstruireRond(const TopoDS_Shape& forme)
{
    const Rond r = analyserRond(forme);
    try
    {
        if (r.sphere)
            return BRepPrimAPI_MakeSphere(r.centre, r.rayon).Shape();
        if (r.cylindre)
            return BRepPrimAPI_MakeCylinder(gp_Ax2(r.centre, r.axe), r.rayon, r.hauteur).Shape();
    }
    catch (const Standard_Failure&)
    {
    }
    return forme;
}

TopoDS_Shape changerDiametre(const TopoDS_Shape& forme, double diametre)
{
    if (diametre <= 1e-6)
        return forme;

    const Rond r = analyserRond(forme);
    const double nouveauRayon = diametre / 2.0;

    if (r.sphere)
    {
        gp_Trsf echelle;
        echelle.SetScale(r.centre, nouveauRayon / r.rayon);
        return BRepBuilderAPI_Transform(forme, echelle, true).Shape();
    }
    if (r.cylindre)
        return BRepPrimAPI_MakeCylinder(gp_Ax2(r.centre, r.axe), nouveauRayon, r.hauteur).Shape();
    return forme;
}

namespace
{
// Allonge (ou raccourcit) une pièce selon un axe (0 = X, 1 = Y, 2 = Z) en déplaçant sa face
// extrême « haute » : les trous et autres détails des autres endroits ne sont pas déformés.
// Rend false si la pièce n'a pas de face plane à cet endroit.
bool allongerSelonAxe(TopoDS_Shape& forme, int axe, double delta)
{
    Bnd_Box boite;
    BRepBndLib::Add(forme, boite, false);
    if (boite.IsVoid())
        return false;
    double mini[3], maxi[3];
    boite.Get(mini[0], mini[1], mini[2], maxi[0], maxi[1], maxi[2]);

    BRep_Builder    constructeur;
    TopoDS_Compound faces;
    constructeur.MakeCompound(faces);
    int nbFaces = 0;
    for (TopExp_Explorer ex(forme, TopAbs_FACE); ex.More(); ex.Next())
    {
        gp_Pnt point;
        gp_Vec normale;
        if (!reperFacePlane(ex.Current(), point, normale))
            continue;
        const double composantes[3] = {normale.X(), normale.Y(), normale.Z()};
        const double coordonnees[3] = {point.X(), point.Y(), point.Z()};
        if (composantes[axe] > 1.0 - 1e-9 && std::abs(coordonnees[axe] - maxi[axe]) < 1e-6)
        {
            constructeur.Add(faces, ex.Current());
            ++nbFaces;
        }
    }
    if (nbFaces == 0)
        return false;

    const gp_Vec deplacement = gp_Vec(axe == 0 ? 1.0 : 0.0, axe == 1 ? 1.0 : 0.0, axe == 2 ? 1.0 : 0.0) * delta;
    BRepPrimAPI_MakePrism prisme(faces, deplacement);
    if (!prisme.IsDone())
        return false;

    TopoDS_Shape resultat;
    if (delta > 0.0)
    {
        BRepAlgoAPI_Fuse operation(forme, prisme.Shape());
        if (!operation.IsDone())
            return false;
        resultat = operation.Shape();
    }
    else
    {
        BRepAlgoAPI_Cut operation(forme, prisme.Shape());
        if (!operation.IsDone())
            return false;
        resultat = operation.Shape();
    }
    if (resultat.IsNull())
        return false;

    forme = unifierSurveille(resultat);
    return true;
}

TopoDS_Shape redimensionnerBrut(const TopoDS_Shape& forme, double nx, double ny, double nz)
{
    Bnd_Box boite;
    BRepBndLib::Add(forme, boite, false);
    if (boite.IsVoid() || nx <= 1e-6 || ny <= 1e-6 || nz <= 1e-6)
        return forme;

    double x0, y0, z0, x1, y1, z1;
    boite.Get(x0, y0, z0, x1, y1, z1);
    const double dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
    if (dx < 1e-9 || dy < 1e-9 || dz < 1e-9)
        return forme;

    // Parallélépipède aligné sur les axes : seules des faces planes et volume = volume de la boîte
    bool planes = true;
    for (TopExp_Explorer ex(forme, TopAbs_FACE); ex.More(); ex.Next())
    {
        if (BRepAdaptor_Surface(TopoDS::Face(ex.Current())).GetType() != GeomAbs_Plane)
            planes = false;
    }
    GProp_GProps proprietes;
    BRepGProp::VolumeProperties(forme, proprietes);
    if (planes && std::abs(proprietes.Mass() - dx * dy * dz) < 1e-6 * dx * dy * dz)
        return BRepPrimAPI_MakeBox(gp_Pnt(x0, y0, z0), nx, ny, nz).Shape();

    // Cylindre vertical (1 face cylindrique + 2 faces planes) : on le reconstruit au lieu de le
    // déformer (une déformation non uniforme le transformerait en surfaces B-spline fragiles).
    {
        int    nbCylindres = 0, nbPlans = 0, nbAutres = 0;
        bool   vertical = true;
        double rayon = 0.0;
        gp_Pnt centre;
        for (TopExp_Explorer ex(forme, TopAbs_FACE); ex.More(); ex.Next())
        {
            BRepAdaptor_Surface surface(TopoDS::Face(ex.Current()));
            if (surface.GetType() == GeomAbs_Cylinder)
            {
                ++nbCylindres;
                const gp_Cylinder cylindre = surface.Cylinder();
                if (!cylindre.Axis().Direction().IsParallel(gp_Dir(0.0, 0.0, 1.0), 1e-9))
                    vertical = false;
                rayon  = cylindre.Radius();
                centre = cylindre.Axis().Location();
            }
            else if (surface.GetType() == GeomAbs_Plane)
                ++nbPlans;
            else
                ++nbAutres;
        }
        if (nbCylindres == 1 && nbPlans == 2 && nbAutres == 0 && vertical && rayon > 1e-9)
        {
            // Le diamètre est celui des champs X/Y qui a été modifié (les champs ont 2 décimales)
            double diametre = 2.0 * rayon;
            if (std::abs(nx - diametre) > 0.006)
                diametre = nx;
            else if (std::abs(ny - diametre) > 0.006)
                diametre = ny;
            const gp_Ax2 axe(gp_Pnt(centre.X(), centre.Y(), z0), gp_Dir(0.0, 0.0, 1.0));
            return BRepPrimAPI_MakeCylinder(axe, diametre / 2.0, nz).Shape();
        }
    }

    // Pièce à faces planes sur ses côtés « hauts » (bloc percé, pièce évidée...) : on déplace ces
    // faces plutôt que de déformer toute la pièce, ce qui garde les trous intacts.
    {
        TopoDS_Shape essai = forme;
        const double cibles[3]  = {nx, ny, nz};
        const double actuels[3] = {dx, dy, dz};
        bool         ok         = true;
        bool         modifie    = false;
        for (int axe = 0; axe < 3 && ok; ++axe)
        {
            // Les champs ont 2 décimales : on ignore les écarts inférieurs
            double actuel = actuels[axe];
            if (modifie)
            {
                Bnd_Box b;
                BRepBndLib::Add(essai, b, false);
                double a0, a1, a2, b0, b1, b2;
                b.Get(a0, a1, a2, b0, b1, b2);
                const double tailles[3] = {b0 - a0, b1 - a1, b2 - a2};
                actuel = tailles[axe];
            }
            if (std::abs(cibles[axe] - actuel) <= 0.006)
                continue;
            ok = allongerSelonAxe(essai, axe, cibles[axe] - actuel);
            modifie = modifie || ok;
        }
        if (ok && modifie)
            return essai;
    }

    // Sinon : étirement différent selon les axes, coin bas fixe
    const double sx = nx / dx, sy = ny / dy, sz = nz / dz;
    if (std::abs(sx - sy) < 1e-9 && std::abs(sy - sz) < 1e-9)
    {
        gp_Trsf echelle;
        echelle.SetScale(gp_Pnt(x0, y0, z0), sx);
        return BRepBuilderAPI_Transform(forme, echelle, true).Shape();
    }

    gp_GTrsf g;
    g.SetValue(1, 1, sx); g.SetValue(2, 2, sy); g.SetValue(3, 3, sz);
    g.SetValue(1, 4, x0 * (1.0 - sx));
    g.SetValue(2, 4, y0 * (1.0 - sy));
    g.SetValue(3, 4, z0 * (1.0 - sz));
    return BRepBuilderAPI_GTransform(forme, g, true).Shape();
}
} // namespace

TopoDS_Shape redimensionner(const TopoDS_Shape& forme, double nx, double ny, double nz)
{
    // Une dimension trop faible peut faire échouer OpenCascade : dans ce cas (ou si le résultat est
    // invalide) on rend la forme d'origine, ce que l'appelant détecte en comparant les formes.
    try
    {
        const TopoDS_Shape resultat = redimensionnerBrut(forme, nx, ny, nz);
        if (resultat.IsNull() || !BRepCheck_Analyzer(resultat).IsValid())
            return forme;
        return resultat;
    }
    catch (const Standard_Failure&)
    {
        return forme;
    }
}

bool booleen(const TopoDS_Shape& base, const std::vector<TopoDS_Shape>& outils,
             OperationBooleenne operation, TopoDS_Shape& resultat,
             const std::atomic<bool>* annulation)
{
    TopoDS_Shape courant = base;

    for (const TopoDS_Shape& outil : outils)
    {
        // Sur des pièces importées ou très modifiées, OpenCascade peut lever une exception ou ne
        // jamais finir : l'opération tourne donc dans un fil qu'on peut abandonner (25 s au plus),
        // avec une petite tolérance d'abord (rattrape les écarts de ~1e-7 mm), puis sans.
        TopoDS_Shape suivant;
        for (const double flou : {1e-6, 0.0})
        {
            if (!suivant.IsNull())
                break;
            auto                sortie = std::make_shared<TopoDS_Shape>();
            const TopoDS_Shape  a = courant;
            const TopoDS_Shape  b = outil;
            const bool termine = executerAbandonnable(
                [sortie, a, b, operation, flou](const std::shared_ptr<std::atomic<bool>>& arretInterne) {
                    Handle(ArretSurDelai) arret = new ArretSurDelai(25.0, arretInterne.get());
                    try
                    {
                        TopTools_ListOfShape arguments, outilsListe;
                        arguments.Append(a);
                        outilsListe.Append(b);
                        auto lancer = [&](auto& op) {
                            op.SetArguments(arguments);
                            op.SetTools(outilsListe);
                            if (flou > 0.0)
                                op.SetFuzzyValue(flou);
                            op.SetNonDestructive(Standard_True);
                            op.Build(arret->Start());
                            if (!arret->depasse() && op.IsDone())
                                *sortie = op.Shape();
                        };
                        switch (operation)
                        {
                        case OperationBooleenne::Union:
                        {
                            BRepAlgoAPI_Fuse op;
                            lancer(op);
                            break;
                        }
                        case OperationBooleenne::Soustraction:
                        {
                            BRepAlgoAPI_Cut op;
                            lancer(op);
                            break;
                        }
                        case OperationBooleenne::Intersection:
                        {
                            BRepAlgoAPI_Common op;
                            lancer(op);
                            break;
                        }
                        }
                    }
                    catch (const Standard_Failure&)
                    {
                        sortie->Nullify();
                    }
                },
                25.0, annulation);
            if (!termine)
                return false; // trop long : abandonné
            suivant = *sortie;
            // Un résultat sans aucun solide (pièces qui ne se touchent pas, tout soustrait...) est un échec.
            if (!suivant.IsNull() && !TopExp_Explorer(suivant, TopAbs_SOLID).More())
                suivant.Nullify();
        }
        if (suivant.IsNull())
            return false;
        courant = suivant;
    }

    // Fusionne les faces coplanaires issues de l'opération
    if (annulation && annulation->load())
        return false;
    resultat = unifierSurveille(courant, 8.0, &base, annulation);
    return !resultat.IsNull();
}

std::vector<TopoDS_Shape> aretesDe(const std::vector<TopoDS_Shape>& elements)
{
    TopTools_IndexedMapOfShape aretes;
    for (const TopoDS_Shape& element : elements)
    {
        if (element.IsNull())
            continue;
        if (element.ShapeType() == TopAbs_EDGE)
            aretes.Add(element);
        else if (element.ShapeType() == TopAbs_FACE)
            TopExp::MapShapes(element, TopAbs_EDGE, aretes);
    }

    std::vector<TopoDS_Shape> resultat;
    for (int i = 1; i <= aretes.Extent(); ++i)
        resultat.push_back(aretes(i));
    return resultat;
}

bool congeOuChanfrein(const TopoDS_Shape& forme, const std::vector<TopoDS_Shape>& aretes,
                      double distance, bool chanfrein, TopoDS_Shape& resultat)
{
    if (aretes.empty() || distance <= 1e-6)
        return false;

    try
    {
        if (chanfrein)
        {
            BRepFilletAPI_MakeChamfer operation(forme);
            for (const TopoDS_Shape& arete : aretes)
                operation.Add(distance, TopoDS::Edge(arete));
            operation.Build();
            if (!operation.IsDone() || operation.Shape().IsNull())
                return false;
            resultat = operation.Shape();
        }
        else
        {
            BRepFilletAPI_MakeFillet operation(forme);
            for (const TopoDS_Shape& arete : aretes)
                operation.Add(distance, TopoDS::Edge(arete));
            operation.Build();
            if (!operation.IsDone() || operation.Shape().IsNull())
                return false;
            resultat = operation.Shape();
        }
    }
    catch (const Standard_Failure&)
    {
        return false;
    }
    return true;
}

bool supprimerFaces(const TopoDS_Shape& forme, const std::vector<TopoDS_Shape>& faces,
                    TopoDS_Shape& resultat)
{
    if (faces.empty())
        return false;

    try
    {
        BRepAlgoAPI_Defeaturing operation;
        operation.SetShape(forme);
        for (const TopoDS_Shape& face : faces)
            operation.AddFaceToRemove(face);
        operation.SetRunParallel(true);
        operation.Build();

        if (!operation.IsDone() || operation.HasErrors() || operation.Shape().IsNull())
            return false;
        if (!TopExp_Explorer(operation.Shape(), TopAbs_SOLID).More())
            return false;
        resultat = operation.Shape();
    }
    catch (const Standard_Failure&)
    {
        return false;
    }
    return true;
}

bool extruderProfils(const std::vector<TopoDS_Shape>& faces, const gp_Vec& vecteur,
                     TopoDS_Shape& resultat)
{
    if (faces.empty() || vecteur.Magnitude() < 1e-6)
        return false;

    try
    {
        TopoDS_Shape courant;
        for (const TopoDS_Shape& face : faces)
        {
            BRepPrimAPI_MakePrism prisme(face, vecteur);
            if (!prisme.IsDone())
                return false;

            if (courant.IsNull())
            {
                courant = prisme.Shape();
            }
            else
            {
                BRepAlgoAPI_Fuse fusion(courant, prisme.Shape());
                if (!fusion.IsDone())
                    return false;
                courant = fusion.Shape();
            }
        }

        if (courant.IsNull() || !TopExp_Explorer(courant, TopAbs_SOLID).More())
            return false;

        resultat = unifierSurveille(courant);
    }
    catch (const Standard_Failure&)
    {
        return false;
    }
    return !resultat.IsNull();
}

bool percer(const TopoDS_Shape& forme, const TopoDS_Shape& face, double diametre,
            double profondeur, double du, double dv, TopoDS_Shape& resultat,
            std::string* raison)
{
    auto echec = [raison](const std::string& texte) {
        if (raison)
            *raison = texte;
        return false;
    };

    if (diametre <= 1e-6)
        return echec("diamètre nul");

    gp_Pnt point;
    gp_Vec normale;
    if (!reperFacePlane(face, point, normale))
        return echec("la face sélectionnée n'est pas plane");

    try
    {
        // Centre de la face
        GProp_GProps proprietes;
        BRepGProp::SurfaceProperties(face, proprietes);
        const gp_Pnt centre = proprietes.CentreOfMass();

        // Mêmes axes que l'esquisse : u = X du monde (ou Z si la face est verticale)
        const gp_Dir n(normale);
        const gp_Dir indice = std::abs(n.Z()) > 0.9 ? gp_Dir(1.0, 0.0, 0.0) : gp_Dir(0.0, 0.0, 1.0);
        const gp_Ax3 repere(centre, n, indice);
        const gp_Pnt axe = centre.Translated(gp_Vec(repere.XDirection()) * du
                                             + gp_Vec(repere.YDirection()) * dv);

        Bnd_Box boite;
        BRepBndLib::Add(forme, boite, false);
        if (boite.IsVoid())
            return echec("pièce vide");
        double x0, y0, z0, x1, y1, z1;
        boite.Get(x0, y0, z0, x1, y1, z1);
        const double diagonale = std::sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)
                                           + (z1 - z0) * (z1 - z0));
        const double longueur = profondeur > 0.0 ? profondeur : diagonale + 1.0;

        GProp_GProps avant;
        BRepGProp::VolumeProperties(forme, avant);
        const double volumeAvant = std::abs(avant.Mass());

        // Essaie de percer dans le sens « -normale » (vers l'intérieur) ; si rien n'est retiré,
        // essaie l'autre sens. Le foret démarre 1 mm hors de la face pour éviter les faces confondues.
        std::string detail = "aucun essai";
        for (int essai = 0; essai < 2; ++essai)
        {
            const double sens = essai == 0 ? 1.0 : -1.0;
            const gp_Dir vers(-n.X() * sens, -n.Y() * sens, -n.Z() * sens);
            const gp_Pnt depart = axe.Translated(gp_Vec(n) * sens * 1.0);

            BRepPrimAPI_MakeCylinder foret(gp_Ax2(depart, vers), diametre / 2.0, longueur + 1.0);
            foret.Build(); // les primitives ne se construisent qu'à l'appel de Build() / Shape()
            if (!foret.IsDone() || foret.Shape().IsNull())
            {
                detail = "création du foret impossible";
                continue;
            }

            BRepAlgoAPI_Cut coupe(forme, foret.Shape());
            if (!coupe.IsDone() || coupe.HasErrors() || coupe.Shape().IsNull())
            {
                detail = "la découpe a échoué (OpenCascade)";
                continue;
            }
            if (!TopExp_Explorer(coupe.Shape(), TopAbs_SOLID).More())
            {
                detail = "le résultat ne contient plus de solide (trou plus grand que la pièce ?)";
                continue;
            }

            GProp_GProps apres;
            BRepGProp::VolumeProperties(coupe.Shape(), apres);
            if (volumeAvant - std::abs(apres.Mass()) < 1e-6)
            {
                detail = "le trou ne rencontre pas la pièce (décalage trop grand ?)";
                continue;
            }

            resultat = coupe.Shape();
            return true;
        }
        return echec(detail);
    }
    catch (const Standard_Failure& e)
    {
        return echec(std::string("erreur OpenCascade : ") + (e.GetMessageString() ? e.GetMessageString() : ""));
    }
}

Verification verifier(const TopoDS_Shape& forme)
{
    Verification v;
    if (forme.IsNull())
        return v;

    try
    {
        v.valide = BRepCheck_Analyzer(forme).IsValid();
    }
    catch (const Standard_Failure&)
    {
        v.valide = false;
    }

    for (TopExp_Explorer ex(forme, TopAbs_SOLID); ex.More(); ex.Next())
        ++v.nbSolides;

    GProp_GProps proprietes;
    BRepGProp::VolumeProperties(forme, proprietes);
    v.volume = proprietes.Mass();

    Bnd_Box boite;
    BRepBndLib::Add(forme, boite, false);
    if (!boite.IsVoid())
    {
        double x0, y0, z0, x1, y1, z1;
        boite.Get(x0, y0, z0, x1, y1, z1);
        v.dx = x1 - x0;
        v.dy = y1 - y0;
        v.dz = z1 - z0;
    }
    return v;
}

ParoisFines controlerParois(const TopoDS_Shape& forme, double seuil)
{
    ParoisFines resultat;
    if (forme.IsNull())
        return resultat;

    try
    {
        Bnd_Box boite;
        BRepBndLib::Add(forme, boite, false);
        if (boite.IsVoid())
            return resultat;
        const double diagonale = std::sqrt(boite.SquareExtent());

        int nbFaces = 0;
        for (TopExp_Explorer ex(forme, TopAbs_FACE); ex.More(); ex.Next())
            ++nbFaces;
        if (nbFaces == 0)
            return resultat;

        // Nombre de points par côté de face : moins quand il y a beaucoup de faces (temps de calcul)
        const int n = std::max(3, std::min(12, static_cast<int>(std::sqrt(30000.0 / nbFaces))));

        IntCurvesFace_ShapeIntersector intersecteur;
        intersecteur.Load(forme, 1e-6);

        const double decalage = 1e-3; // départ du rayon juste sous la surface, dans la matière
        double      mini = 1e100;
        constexpr std::size_t maxPoints = 300;
        std::vector<gp_Pnt> fins;

        for (TopExp_Explorer ex(forme, TopAbs_FACE); ex.More(); ex.Next())
        {
            const TopoDS_Face face = TopoDS::Face(ex.Current());
            double u0, u1, v0, v1;
            BRepTools::UVBounds(face, u0, u1, v0, v1);
            if (!(u1 - u0 > 1e-9) || !(v1 - v0 > 1e-9) || (u1 - u0) > 1e8 || (v1 - v0) > 1e8)
                continue;

            BRepGProp_Face proprietes(face);
            for (int i = 0; i < n; ++i)
            {
                for (int j = 0; j < n; ++j)
                {
                    const double u = u0 + (u1 - u0) * (i + 0.5) / n;
                    const double v = v0 + (v1 - v0) * (j + 0.5) / n;

                    BRepClass_FaceClassifier classeur(face, gp_Pnt2d(u, v), 1e-7);
                    if (classeur.State() != TopAbs_IN)
                        continue;

                    gp_Pnt point;
                    gp_Vec normale;
                    proprietes.Normal(u, v, point, normale);
                    if (normale.Magnitude() < 1e-12)
                        continue;
                    normale.Normalize();

                    const gp_Dir  vers_matiere(-normale.X(), -normale.Y(), -normale.Z());
                    const gp_Pnt  depart = point.Translated(gp_Vec(vers_matiere) * decalage);
                    intersecteur.PerformNearest(gp_Lin(depart, vers_matiere), 0.0, 2.0 * diagonale);
                    if (intersecteur.NbPnt() < 1)
                        continue;

                    const double epaisseur = intersecteur.WParameter(1) + decalage;
                    if (epaisseur < 1e-6)
                        continue;

                    resultat.mesure = true;
                    mini = std::min(mini, epaisseur);
                    if (epaisseur < seuil)
                    {
                        ++resultat.nbPointsFins;
                        fins.push_back(point);
                    }
                }
            }
        }

        if (resultat.mesure)
            resultat.epaisseurMin = mini;

        // On ne garde qu'un échantillon régulier des points trop fins pour les afficher.
        if (fins.size() <= maxPoints)
        {
            resultat.points = fins;
        }
        else
        {
            const double pas = static_cast<double>(fins.size()) / maxPoints;
            for (std::size_t k = 0; k < maxPoints; ++k)
                resultat.points.push_back(fins[static_cast<std::size_t>(k * pas)]);
        }
    }
    catch (const Standard_Failure&)
    {
        // Mesure impossible sur cette forme : on rend ce qui a été trouvé
    }
    return resultat;
}

bool evider(const TopoDS_Shape& forme, const std::vector<TopoDS_Shape>& facesOuvertes,
            double epaisseur, TopoDS_Shape& resultat)
{
    if (facesOuvertes.empty() || epaisseur <= 1e-6)
        return false;

    try
    {
        TopTools_ListOfShape ouvertes;
        for (const TopoDS_Shape& face : facesOuvertes)
            ouvertes.Append(face);

        // Décalage négatif : la paroi est creusée vers l'intérieur.
        BRepOffsetAPI_MakeThickSolid evidement;
        evidement.MakeThickSolidByJoin(forme, ouvertes, -epaisseur, 1.0e-3, BRepOffset_Skin, false, false,
                                       GeomAbs_Arc);
        if (!evidement.IsDone() || evidement.Shape().IsNull()
            || !TopExp_Explorer(evidement.Shape(), TopAbs_SOLID).More())
            return false;

        resultat = evidement.Shape();
    }
    catch (const Standard_Failure&)
    {
        return false;
    }
    return true;
}

} // namespace modelisation
