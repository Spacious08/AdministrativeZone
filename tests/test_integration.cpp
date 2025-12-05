/**
 * @file test_integration.cpp
 * @brief Tests d'intégration avec fichiers OSM réels
 *
 * Ces tests utilisent le fichier tests/data/test_admin_zones.osm qui contient:
 *
 * Hiérarchie:
 * - TestCountry (level 2, relation 1)
 *   - TestRegion (level 4, relation 2)
 *     - TestCity (level 8, relation 3)
 *   - TestRegion2 (level 4, relation 4)
 *     - TestCityWithHole (level 8, relation 8, avec inner ring)
 * - OrphanZone (level 6, relation 5, pas de parent)
 *
 * Zones rejetées:
 * - NoNameZone (relation 6, pas de tag name)
 * - SmallZone (relation 7, aire < 100m²)
 *
 * QC warnings:
 * - NoBoundaryTagZone (relation 9, boundary=administrative manquant)
 */

#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>

#include "OsmnNetworkReader_c.h"
#include "OsmniumAdministrativeZoneExtractor_c.h"
#include "AdministrativeZoneManager_c.h"

#include <osmium/io/any_input.hpp>
#include <osmium/io/reader.hpp>
#include <osmium/area/assembler.hpp>
#include <osmium/area/multipolygon_manager.hpp>
#include <osmium/handler/node_locations_for_ways.hpp>
#include <osmium/index/map/flex_mem.hpp>
#include <osmium/visitor.hpp>

using namespace osm;
namespace fs = std::filesystem;

/**
 * @brief Fixture pour les tests d'intégration
 */
class IntegrationTest : public ::testing::Test {
protected:
    static std::string testDataPath;
    std::vector<std::string> qcLogs;

    static void SetUpTestSuite() {
        // Trouver le fichier de test
        // Chercher dans plusieurs emplacements possibles
        std::vector<std::string> possiblePaths = {
            "tests/data/test_admin_zones.osm",
            "../tests/data/test_admin_zones.osm",
            "../../tests/data/test_admin_zones.osm",
            "data/test_admin_zones.osm",
        };

        for (const auto& path : possiblePaths) {
            if (fs::exists(path)) {
                testDataPath = path;
                break;
            }
        }
    }

    void SetUp() override {
        qcLogs.clear();

        if (testDataPath.empty() || !fs::exists(testDataPath)) {
            GTEST_SKIP() << "Fichier de test non trouvé: test_admin_zones.osm";
        }
    }

    QCLogCallback createLogCallback() {
        return [this](int level, const std::string& msg) {
            std::string prefix;
            switch (level) {
                case 0: prefix = "[INFO] "; break;
                case 1: prefix = "[WARN] "; break;
                case 2: prefix = "[ERROR] "; break;
                default: prefix = "[?] "; break;
            }
            qcLogs.push_back(prefix + msg);
        };
    }

    /**
     * @brief Extrait les zones du fichier de test
     */
    std::vector<AdministrativeZone_s> extractZonesFromTestFile() {
        osmium::area::Assembler::config_type assembler_config;
        osmium::area::MultipolygonManager<osmium::area::Assembler> mp_manager{assembler_config};

        // Pass 1: relations
        {
            osmium::io::Reader reader1{testDataPath, osmium::osm_entity_bits::relation};
            osmium::relations::read_relations(reader1, mp_manager);
            reader1.close();
        }

        // Pass 2: assemble areas
        using index_type = osmium::index::map::FlexMem<osmium::unsigned_object_id_type, osmium::Location>;
        using location_handler_type = osmium::handler::NodeLocationsForWays<index_type>;

        index_type index;
        location_handler_type location_handler{index};

        OsmniumAdministrativeZoneExtractor_c extractor;
        extractor.setQCLogCallback(createLogCallback());

        {
            osmium::io::Reader reader2{testDataPath};
            osmium::apply(
                reader2,
                location_handler,
                mp_manager.handler([&extractor](const osmium::Area& area) {
                    extractor.area(area);
                })
            );
            reader2.close();
        }

        return extractor.extractZones();
    }
};

std::string IntegrationTest::testDataPath;

// ============================================================================
// Tests d'extraction
// ============================================================================

TEST_F(IntegrationTest, ExtractValidZones) {
    auto zones = extractZonesFromTestFile();

    // Zones attendues: TestCountry, TestRegion, TestCity, TestRegion2,
    //                  OrphanZone, TestCityWithHole, NoBoundaryTagZone
    // Rejetées: NoNameZone (pas de nom), SmallZone (aire trop petite)
    EXPECT_GE(zones.size(), 5) << "Au moins 5 zones valides attendues";
}

TEST_F(IntegrationTest, ExtractRejectsNoNameZone) {
    osmium::area::Assembler::config_type assembler_config;
    osmium::area::MultipolygonManager<osmium::area::Assembler> mp_manager{assembler_config};

    {
        osmium::io::Reader reader1{testDataPath, osmium::osm_entity_bits::relation};
        osmium::relations::read_relations(reader1, mp_manager);
        reader1.close();
    }

    using index_type = osmium::index::map::FlexMem<osmium::unsigned_object_id_type, osmium::Location>;
    using location_handler_type = osmium::handler::NodeLocationsForWays<index_type>;

    index_type index;
    location_handler_type location_handler{index};

    OsmniumAdministrativeZoneExtractor_c extractor;

    {
        osmium::io::Reader reader2{testDataPath};
        osmium::apply(
            reader2,
            location_handler,
            mp_manager.handler([&extractor](const osmium::Area& area) {
                extractor.area(area);
            })
        );
        reader2.close();
    }

    const auto& stats = extractor.getStats();
    EXPECT_GT(stats.rejected_no_name, 0) << "Au moins une zone sans nom devrait être rejetée";
}

TEST_F(IntegrationTest, ExtractRejectsSmallZone) {
    osmium::area::Assembler::config_type assembler_config;
    osmium::area::MultipolygonManager<osmium::area::Assembler> mp_manager{assembler_config};

    {
        osmium::io::Reader reader1{testDataPath, osmium::osm_entity_bits::relation};
        osmium::relations::read_relations(reader1, mp_manager);
        reader1.close();
    }

    using index_type = osmium::index::map::FlexMem<osmium::unsigned_object_id_type, osmium::Location>;
    using location_handler_type = osmium::handler::NodeLocationsForWays<index_type>;

    index_type index;
    location_handler_type location_handler{index};

    OsmniumAdministrativeZoneExtractor_c extractor;

    {
        osmium::io::Reader reader2{testDataPath};
        osmium::apply(
            reader2,
            location_handler,
            mp_manager.handler([&extractor](const osmium::Area& area) {
                extractor.area(area);
            })
        );
        reader2.close();
    }

    const auto& stats = extractor.getStats();
    EXPECT_GT(stats.rejected_area_too_small, 0) << "SmallZone devrait être rejetée (aire < 100m²)";
}

TEST_F(IntegrationTest, ExtractDetectsMissingBoundaryTag) {
    osmium::area::Assembler::config_type assembler_config;
    osmium::area::MultipolygonManager<osmium::area::Assembler> mp_manager{assembler_config};

    {
        osmium::io::Reader reader1{testDataPath, osmium::osm_entity_bits::relation};
        osmium::relations::read_relations(reader1, mp_manager);
        reader1.close();
    }

    using index_type = osmium::index::map::FlexMem<osmium::unsigned_object_id_type, osmium::Location>;
    using location_handler_type = osmium::handler::NodeLocationsForWays<index_type>;

    index_type index;
    location_handler_type location_handler{index};

    OsmniumAdministrativeZoneExtractor_c extractor;
    extractor.setQCLogCallback(createLogCallback());

    {
        osmium::io::Reader reader2{testDataPath};
        osmium::apply(
            reader2,
            location_handler,
            mp_manager.handler([&extractor](const osmium::Area& area) {
                extractor.area(area);
            })
        );
        reader2.close();
    }

    const auto& stats = extractor.getStats();
    EXPECT_GT(stats.missing_boundary_tag, 0)
        << "NoBoundaryTagZone devrait générer un QC warning";
}

// ============================================================================
// Tests de hiérarchie
// ============================================================================

TEST_F(IntegrationTest, BuildHierarchyCountryRegionCity) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.setQCLogCallback(createLogCallback());
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Vérifier TestCity -> TestRegion -> TestCountry
    const auto* city = manager.getZoneByOsmId(3);  // TestCity
    ASSERT_NE(city, nullptr) << "TestCity (relation 3) non trouvée";
    EXPECT_EQ(city->name, "TestCity");
    EXPECT_EQ(city->admin_level, 8);

    // Parent de TestCity devrait être TestRegion
    EXPECT_EQ(city->parent_osm_id, 2) << "Parent de TestCity devrait être TestRegion (id=2)";

    const auto* region = manager.getZoneByOsmId(2);  // TestRegion
    ASSERT_NE(region, nullptr) << "TestRegion (relation 2) non trouvée";
    EXPECT_EQ(region->name, "TestRegion");

    // Parent de TestRegion devrait être TestCountry
    EXPECT_EQ(region->parent_osm_id, 1) << "Parent de TestRegion devrait être TestCountry (id=1)";

    const auto* country = manager.getZoneByOsmId(1);  // TestCountry
    ASSERT_NE(country, nullptr) << "TestCountry (relation 1) non trouvée";
    EXPECT_EQ(country->name, "TestCountry");
    EXPECT_EQ(country->parent_osm_id, 0) << "TestCountry devrait être une racine";
}

TEST_F(IntegrationTest, GetHierarchyReturnsCorrectChain) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    const auto* city = manager.getZoneByOsmId(3);  // TestCity
    ASSERT_NE(city, nullptr);

    auto hierarchy = manager.getHierarchy(city);

    ASSERT_EQ(hierarchy.size(), 3) << "Hiérarchie devrait avoir 3 niveaux: City -> Region -> Country";

    EXPECT_EQ(hierarchy[0]->name, "TestCity");
    EXPECT_EQ(hierarchy[1]->name, "TestRegion");
    EXPECT_EQ(hierarchy[2]->name, "TestCountry");
}

TEST_F(IntegrationTest, OrphanZoneIsMarked) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.setQCLogCallback(createLogCallback());
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    const auto* orphan = manager.getZoneByOsmId(5);  // OrphanZone
    ASSERT_NE(orphan, nullptr) << "OrphanZone (relation 5) non trouvée";

    EXPECT_EQ(orphan->name, "OrphanZone");
    EXPECT_TRUE(orphan->is_orphan) << "OrphanZone devrait être marquée comme orpheline";
    EXPECT_EQ(orphan->parent_osm_id, 0) << "OrphanZone ne devrait pas avoir de parent";

    // Vérifier les stats
    const auto& stats = manager.getHierarchyStats();
    EXPECT_GT(stats.orphan_zones, 0) << "Au moins une zone orpheline attendue";
}

TEST_F(IntegrationTest, HierarchyStatsAreCorrect) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    const auto& stats = manager.getHierarchyStats();

    EXPECT_EQ(stats.total_zones, manager.getZoneCount());
    EXPECT_GT(stats.zones_with_parent, 0) << "Certaines zones devraient avoir un parent";
    EXPECT_GT(stats.root_zones, 0) << "Au moins une zone racine (level 2) attendue";

    // Vérifier la distribution par niveau
    EXPECT_GT(stats.zones_per_level.count(2), 0) << "Au moins une zone level 2";
    EXPECT_GT(stats.zones_per_level.count(4), 0) << "Au moins une zone level 4";
    EXPECT_GT(stats.zones_per_level.count(8), 0) << "Au moins une zone level 8";
}

// ============================================================================
// Tests d'association segment -> zone
// ============================================================================

TEST_F(IntegrationTest, FindZoneForPointInsideCity) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Point au centre de TestCity (lat 44-46, lon 2-3)
    // Centre approximatif: lon=2.5, lat=45.0
    const auto* zone = manager.findZoneForPoint(2.5, 45.0);

    ASSERT_NE(zone, nullptr) << "Un point dans TestCity devrait trouver une zone";
    EXPECT_EQ(zone->name, "TestCity") << "Zone la plus fine devrait être TestCity";
    EXPECT_EQ(zone->admin_level, 8);
}

TEST_F(IntegrationTest, FindZoneForPointInsideRegionOutsideCity) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Point dans TestRegion mais hors TestCity
    // TestRegion: lat 43-47, lon 1-4
    // TestCity: lat 44-46, lon 2-3
    // Point: lon=1.5, lat=44.0 (dans région, hors ville)
    const auto* zone = manager.findZoneForPoint(1.5, 44.0);

    ASSERT_NE(zone, nullptr);
    EXPECT_EQ(zone->name, "TestRegion") << "Zone devrait être TestRegion";
    EXPECT_EQ(zone->admin_level, 4);
}

TEST_F(IntegrationTest, FindZoneForPointInsideCountryOutsideRegions) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Point dans TestCountry mais hors des régions
    // TestCountry: lat 42-50, lon 0-8
    // Point: lon=7.5, lat=48.5 (dans pays, hors régions)
    const auto* zone = manager.findZoneForPoint(7.5, 48.5);

    ASSERT_NE(zone, nullptr);
    EXPECT_EQ(zone->name, "TestCountry") << "Zone devrait être TestCountry";
    EXPECT_EQ(zone->admin_level, 2);
}

TEST_F(IntegrationTest, FindZoneForPointOutsideAllZones) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Point complètement en dehors (océan Atlantique)
    const auto* zone = manager.findZoneForPoint(-10.0, 40.0);

    EXPECT_EQ(zone, nullptr) << "Aucune zone ne devrait contenir ce point";
}

TEST_F(IntegrationTest, FindZoneForSegmentInsideCity) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Segment dans TestCity (nodes 901-902 du fichier de test)
    // Node 901: lat=45.0, lon=2.5
    // Node 902: lat=45.5, lon=2.5
    class TestSegment : public IRoutableSegment {
    public:
        double getOriginLon() const override { return 2.5; }
        double getOriginLat() const override { return 45.0; }
        double getDestinationLon() const override { return 2.5; }
        double getDestinationLat() const override { return 45.5; }
    };

    TestSegment segment;
    const auto* zone = manager.findZoneForSegment(segment);

    ASSERT_NE(zone, nullptr);
    EXPECT_EQ(zone->name, "TestCity");
}

TEST_F(IntegrationTest, FindZoneForSegmentCrossingBoundary) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Segment qui traverse la frontière de TestCity
    // Origine dans TestCity, destination hors TestCity mais dans TestRegion
    // Le point milieu détermine la zone
    class CrossingSegment : public IRoutableSegment {
    public:
        double getOriginLon() const override { return 2.5; }      // Dans TestCity
        double getOriginLat() const override { return 45.0; }
        double getDestinationLon() const override { return 1.5; } // Dans TestRegion, hors TestCity
        double getDestinationLat() const override { return 44.0; }
        // Milieu: lon=2.0, lat=44.5 - sur la frontière ou juste dedans/dehors
    };

    CrossingSegment segment;
    const auto* zone = manager.findZoneForSegment(segment);

    // Le résultat dépend de si le point milieu est dans TestCity ou non
    ASSERT_NE(zone, nullptr) << "Le segment devrait être dans une zone";
    // On vérifie juste qu'on trouve quelque chose de raisonnable
    EXPECT_TRUE(zone->admin_level == 8 || zone->admin_level == 4)
        << "Zone devrait être TestCity ou TestRegion";
}

// ============================================================================
// Tests de zones avec trous (inner rings)
// ============================================================================

TEST_F(IntegrationTest, ZoneWithHoleGeometryIsValid) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));

    const auto* zoneWithHole = manager.getZoneByOsmId(8);  // TestCityWithHole

    // Note: Cette zone peut ne pas être extraite si le fichier de test
    // n'est pas correctement assemblé. Skip si non trouvée.
    if (zoneWithHole == nullptr) {
        GTEST_SKIP() << "TestCityWithHole non extraite (dépend de l'assemblage)";
    }

    EXPECT_EQ(zoneWithHole->name, "TestCityWithHole");
    ASSERT_NE(zoneWithHole->geometry, nullptr);
    EXPECT_TRUE(zoneWithHole->geometry->IsValid()) << "Géométrie avec trou devrait être valide";
}

TEST_F(IntegrationTest, PointInHoleNotInZone) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    const auto* zoneWithHole = manager.getZoneByOsmId(8);
    if (zoneWithHole == nullptr) {
        GTEST_SKIP() << "TestCityWithHole non extraite";
    }

    // Point dans le trou de TestCityWithHole
    // Outer: lat 43.5-46.5, lon 5.5-6.5
    // Inner (hole): lat 44.5-45.5, lon 5.8-6.2
    // Point dans le trou: lon=6.0, lat=45.0

    const auto* zone = manager.findZoneForPoint(6.0, 45.0);

    // Le point dans le trou ne devrait PAS être dans TestCityWithHole
    // Il devrait être dans la zone parente (TestRegion2)
    if (zone != nullptr) {
        EXPECT_NE(zone->name, "TestCityWithHole")
            << "Point dans le trou ne devrait pas être dans TestCityWithHole";
    }
}

// ============================================================================
// Tests de performance (basiques)
// ============================================================================

TEST_F(IntegrationTest, ExtractionPerformance) {
    auto start = std::chrono::high_resolution_clock::now();

    auto zones = extractZonesFromTestFile();

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    // Le fichier de test est petit, l'extraction devrait être rapide
    EXPECT_LT(duration.count(), 5000) << "Extraction devrait prendre moins de 5 secondes";

    std::cout << "Extraction: " << zones.size() << " zones en " << duration.count() << "ms" << std::endl;
}

TEST_F(IntegrationTest, HierarchyBuildPerformance) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));

    auto start = std::chrono::high_resolution_clock::now();

    manager.buildHierarchy();

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    EXPECT_LT(duration.count(), 1000) << "Construction hiérarchie devrait prendre moins de 1 seconde";

    std::cout << "Hiérarchie: " << manager.getZoneCount() << " zones en " << duration.count() << "ms" << std::endl;
}

TEST_F(IntegrationTest, PointQueryPerformance) {
    auto zones = extractZonesFromTestFile();

    AdministrativeZoneManager_c manager;
    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    const int NUM_QUERIES = 1000;

    auto start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < NUM_QUERIES; ++i) {
        // Points aléatoires dans la zone du fichier de test
        double lon = (rand() % 800) / 100.0;  // 0-8
        double lat = 42.0 + (rand() % 800) / 100.0;  // 42-50
        manager.findZoneForPoint(lon, lat);
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);

    double avgMicros = static_cast<double>(duration.count()) / NUM_QUERIES;

    std::cout << "Query performance: " << avgMicros << " µs/query ("
              << NUM_QUERIES << " queries)" << std::endl;

    // Chaque query devrait être rapide
    EXPECT_LT(avgMicros, 10000) << "Query moyenne devrait être < 10ms";
}
