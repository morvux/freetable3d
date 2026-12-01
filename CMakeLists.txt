cmake_minimum_required(VERSION 3.16)
project(FreeTable3D VERSION 0.1.7 LANGUAGES CXX)

# Sans précision, on compile en Release (optimisé) : beaucoup plus fluide.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Type de compilation" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# Qt 6 : interface graphique (LGPL)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Threads REQUIRED)

# OpenCascade : on évite find_package(OpenCASCADE), dont la config Debian
# exige VTK. On localise directement les en-têtes et les bibliothèques.
find_path(OCCT_INCLUDE_DIR Standard_Version.hxx
          PATH_SUFFIXES opencascade REQUIRED)

set(OCCT_LIB_NAMES
    TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep
    TKGeomAlgo TKTopAlgo TKPrim TKMesh TKBO TKFillet TKOffset TKShHealing
    TKXSBase TKService TKHLR TKV3d TKOpenGl)

set(OCCT_LIBRARIES "")
foreach(nom ${OCCT_LIB_NAMES})
    find_library(OCCT_LIB_${nom} NAMES ${nom} REQUIRED)
    list(APPEND OCCT_LIBRARIES ${OCCT_LIB_${nom}})
endforeach()

# Les bibliothèques d'échange de fichiers ont changé de nom selon la version
# d'OpenCascade (TKSTL/TKDESTL, TKSTEP/TKDESTEP).
find_library(OCCT_LIB_STL  NAMES TKSTL  TKDESTL  REQUIRED)
find_library(OCCT_LIB_STEP NAMES TKSTEP TKDESTEP REQUIRED)
# Noms des pièces dans les fichiers STEP : document XDE (TKXCAF) et OCAF (TKLCAF, TKCAF, TKCDF).
# STEPCAFControl est dans TKXDESTEP (OpenCascade 7.6) ou TKDESTEP (7.8).
find_library(OCCT_LIB_XSTEP NAMES TKXDESTEP TKDESTEP REQUIRED)
find_library(OCCT_LIB_XCAF  NAMES TKXCAF REQUIRED)
find_library(OCCT_LIB_LCAF  NAMES TKLCAF REQUIRED)
find_library(OCCT_LIB_CAF   NAMES TKCAF REQUIRED)
find_library(OCCT_LIB_CDF   NAMES TKCDF REQUIRED)
list(APPEND OCCT_LIBRARIES ${OCCT_LIB_STL} ${OCCT_LIB_STEP} ${OCCT_LIB_XSTEP}
     ${OCCT_LIB_XCAF} ${OCCT_LIB_LCAF} ${OCCT_LIB_CAF} ${OCCT_LIB_CDF})

add_executable(freetable3d
    src/main.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/ViewerWidget.h
    src/ViewerWidget.cpp
    src/ViewerWidgetEtirement.cpp
    src/ViewerWidgetEsquisse.cpp
    src/ViewerWidgetMesure.cpp
    src/DialogueDimensions.h
    src/DialogueDimensions.cpp
    src/DialogueTransformation.h
    src/DialogueTransformation.cpp
    src/Document.h
    src/Document.cpp
    src/PanneauProprietes.h
    src/PanneauProprietes.cpp
    src/Esquisse.h
    src/Icones.h
    src/Icones.cpp
    src/Traduction.h
    src/Traduction.cpp
    src/TraductionEn.cpp
    src/Modelisation.h
    src/Modelisation.cpp
    src/GrilleAxes.h
    src/GrilleAxes.cpp
    src/AncragesMesure.h
    src/AncragesMesure.cpp
    src/CotesEsquisse.h
    src/CotesEsquisse.cpp
    ressources.qrc)

# Windows : application graphique, sans fenêtre de console noire.
if(WIN32)
    set_target_properties(freetable3d PROPERTIES WIN32_EXECUTABLE ON)
    # Icône intégrée à l'exécutable (Explorateur de fichiers, barre des tâches)
    enable_language(RC)
    set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} -I${CMAKE_SOURCE_DIR}/packaging/windows")
    target_sources(freetable3d PRIVATE packaging/windows/freetable3d.rc)
    # Pile de 32 Mo (1 Mo par défaut sous Windows, contre 8 Mo sous Linux) : OpenCascade appelle
    # des fonctions très récursives (booléennes, fusion de faces) qui la dépassent sur les pièces
    # complexes. Cette taille s'applique aussi aux fils de calcul.
    if(MINGW)
        target_link_options(freetable3d PRIVATE -Wl,--stack,33554432)
    endif()
endif()

# Numéro de version, affiché dans « À propos »
target_compile_definitions(freetable3d PRIVATE FREETABLE3D_VERSION="${PROJECT_VERSION}")

target_include_directories(freetable3d PRIVATE ${OCCT_INCLUDE_DIR})
target_link_libraries(freetable3d PRIVATE Qt6::Widgets Threads::Threads ${OCCT_LIBRARIES})

# --- Tests automatiques du noyau (sans interface graphique) ---
#   cmake -B build -DFREETABLE3D_TESTS=ON && cmake --build build -j && ctest --test-dir build --output-on-failure
option(FREETABLE3D_TESTS "Compiler les tests automatiques du noyau" OFF)
if(FREETABLE3D_TESTS)
    enable_testing()
    add_executable(test_noyau
        tests/test_noyau.cpp
        src/Modelisation.h
        src/Modelisation.cpp
        src/Document.h
        src/Document.cpp
        src/AncragesMesure.h
        src/AncragesMesure.cpp)
    target_include_directories(test_noyau PRIVATE ${OCCT_INCLUDE_DIR})
    target_link_libraries(test_noyau PRIVATE Threads::Threads ${OCCT_LIBRARIES})
    add_test(NAME noyau COMMAND test_noyau)
endif()

# --- Installation et paquet Debian (.deb) ---
include(GNUInstallDirs)
install(TARGETS freetable3d RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES packaging/freetable3d.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES packaging/freetable3d.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES packaging/io.github.morvux.freetable3d.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR} RENAME copyright)

set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGE_NAME "freetable3d")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_CONTACT "Olivier KREUDER <okpcbrumath@orange.fr>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Logiciel libre de CAO pour l'impression 3D")
set(CPACK_PACKAGE_DESCRIPTION
    "FreeTable3D : modélisation 3D simple pour l'impression 3D, écrit en C++ avec OpenCascade et Qt 6.")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/morvux/freetable3d")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Olivier KREUDER <okpcbrumath@orange.fr>")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)   # dépendances déduites automatiquement
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)  # freetable3d_0.1.0_amd64.deb
include(CPack)
