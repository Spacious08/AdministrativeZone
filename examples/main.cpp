/**
 * @file main.cpp
 * @brief Exemple d'utilisation du système de zones administratives OSM
 *
 * Cet exemple montre comment:
 * 1. Lire un fichier OSM et extraire les zones administratives
 * 2. Interroger les zones pour un point donné
 * 3. Naviguer dans la hiérarchie des zones
 */

#include "OsmnNetworkReader_c.h"

#include <iostream>
#include <iomanip>

using namespace osm;

/**
 * @brief Callback de logging pour afficher les messages QC
 */
void logCallback(int level, const std::string& message) {
    const char* prefix;
    switch (level) {
        case 0: prefix = "[INFO]    "; break;
        case 1: prefix = "[WARNING] "; break;
        case 2: prefix = "[ERROR]   "; break;
        default: prefix = "[???]     "; break;
    }
    std::cerr << prefix << message << std::endl;
}

/**
 * @brief Affiche les informations d'une zone
 */
void printZone(const AdministrativeZone_s* zone, int indent = 0) {
    if (!zone) return;

    std::string pad(indent * 2, ' ');
    std::cout << pad << "- " << zone->name
              << " (level " << zone->admin_level
              << ", OSM ID " << zone->osm_id
              << ", " << std::fixed << std::setprecision(2)
              << zone->area_m2 / 1e6 << " km²)" << std::endl;
}

/**
 * @brief Affiche la hiérarchie complète d'une zone
 */
void printHierarchy(const std::vector<const AdministrativeZone_s*>& hierarchy) {
    std::cout << "Hiérarchie (" << hierarchy.size() << " niveaux):" << std::endl;
    for (size_t i = 0; i < hierarchy.size(); ++i) {
        printZone(hierarchy[i], static_cast<int>(i));
    }
}

/**
 * @brief Affiche les statistiques d'extraction
 */
void printStats(const OsmnNetworkReader_c::ReadStats& stats) {
    std::cout << "\n=== Statistiques d'extraction ===" << std::endl;
    std::cout << "Zones traitées:     " << stats.extraction_stats.total_areas_processed << std::endl;
    std::cout << "Zones valides:      " << stats.extraction_stats.valid_zones_extracted << std::endl;
    std::cout << "Rejetées (no name): " << stats.extraction_stats.rejected_no_name << std::endl;
    std::cout << "Rejetées (no level):" << stats.extraction_stats.rejected_no_admin_level << std::endl;
    std::cout << "Rejetées (geom):    " << stats.extraction_stats.rejected_invalid_geometry << std::endl;
    std::cout << "Rejetées (aire):    " << stats.extraction_stats.rejected_area_too_small << std::endl;
    std::cout << "Géométries réparées:" << stats.extraction_stats.repaired_geometries << std::endl;

    std::cout << "\n=== Statistiques hiérarchie ===" << std::endl;
    std::cout << "Total zones:        " << stats.hierarchy_stats.total_zones << std::endl;
    std::cout << "Avec parent:        " << stats.hierarchy_stats.zones_with_parent << std::endl;
    std::cout << "Racines:            " << stats.hierarchy_stats.root_zones << std::endl;
    std::cout << "Orphelins:          " << stats.hierarchy_stats.orphan_zones << std::endl;

    std::cout << "\nDistribution par niveau:" << std::endl;
    for (const auto& [level, count] : stats.hierarchy_stats.zones_per_level) {
        std::cout << "  Level " << level << ": " << count << " zones" << std::endl;
    }
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <fichier.osm.pbf> [lon] [lat]" << std::endl;
        std::cerr << std::endl;
        std::cerr << "Exemples:" << std::endl;
        std::cerr << "  " << argv[0] << " france.osm.pbf" << std::endl;
        std::cerr << "  " << argv[0] << " france.osm.pbf 2.3522 48.8566  # Paris" << std::endl;
        return 1;
    }

    std::string filename = argv[1];

    // Coordonnées optionnelles pour test
    double testLon = 0.0, testLat = 0.0;
    bool hasTestPoint = false;
    if (argc >= 4) {
        testLon = std::stod(argv[2]);
        testLat = std::stod(argv[3]);
        hasTestPoint = true;
    }

    // Créer le lecteur
    OsmnNetworkReader_c reader;
    reader.setQCLogCallback(logCallback);

    std::cout << "Lecture de " << filename << "..." << std::endl;

    // Lire le fichier
    if (!reader.read(filename)) {
        std::cerr << "Erreur lors de la lecture du fichier" << std::endl;
        return 1;
    }

    // Afficher les statistiques
    printStats(reader.getReadStats());

    // Accéder au gestionnaire de zones
    const auto& manager = reader.getAdminZoneManager();

    std::cout << "\n=== Zones chargées ===" << std::endl;
    std::cout << "Total: " << manager.getZoneCount() << " zones" << std::endl;

    // Exemple: lister les zones de niveau 2 (pays)
    auto countries = manager.getZonesByLevel(2);
    if (!countries.empty()) {
        std::cout << "\nPays (level 2):" << std::endl;
        for (const auto* country : countries) {
            printZone(country, 1);
        }
    }

    // Test avec un point
    if (hasTestPoint) {
        std::cout << "\n=== Test point (" << testLon << ", " << testLat << ") ===" << std::endl;

        const auto* zone = manager.findZoneForPoint(testLon, testLat);
        if (zone) {
            std::cout << "Zone trouvée: " << zone->name << std::endl;

            auto hierarchy = manager.getHierarchy(zone);
            printHierarchy(hierarchy);
        } else {
            std::cout << "Aucune zone trouvée pour ce point" << std::endl;
        }
    }

    // Exemple: quelques villes françaises (si France chargée)
    if (!hasTestPoint && manager.getZoneCount() > 0) {
        std::cout << "\n=== Tests de points (exemples) ===" << std::endl;

        struct TestPoint {
            double lon, lat;
            const char* name;
        };

        TestPoint tests[] = {
            {2.3522, 48.8566, "Paris"},
            {4.8357, 45.7640, "Lyon"},
            {-1.5536, 47.2184, "Nantes"},
            {7.7521, 48.5734, "Strasbourg"},
        };

        for (const auto& test : tests) {
            const auto* zone = manager.findZoneForPoint(test.lon, test.lat);
            std::cout << "\n" << test.name << " (" << test.lon << ", " << test.lat << "):" << std::endl;
            if (zone) {
                auto hierarchy = manager.getHierarchy(zone);
                for (const auto* z : hierarchy) {
                    std::cout << "  -> " << z->name << " (level " << z->admin_level << ")" << std::endl;
                }
            } else {
                std::cout << "  -> Aucune zone trouvée" << std::endl;
            }
        }
    }

    return 0;
}
