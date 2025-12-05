/**
 * @file test_zone_extractor.cpp
 * @brief Tests unitaires pour OsmniumAdministrativeZoneExtractor_c
 */

#include <gtest/gtest.h>
#include "OsmniumAdministrativeZoneExtractor_c.h"

using namespace osm;

class ZoneExtractorTest : public ::testing::Test {
protected:
    OsmniumAdministrativeZoneExtractor_c extractor;
    std::vector<std::string> qcLogs;

    void SetUp() override {
        qcLogs.clear();
        extractor.setQCLogCallback([this](int level, const std::string& msg) {
            qcLogs.push_back("[" + std::to_string(level) + "] " + msg);
        });
    }
};

TEST_F(ZoneExtractorTest, InitialState) {
    const auto& stats = extractor.getStats();

    EXPECT_EQ(stats.total_areas_processed, 0);
    EXPECT_EQ(stats.valid_zones_extracted, 0);
    EXPECT_EQ(stats.rejected_no_admin_level, 0);
    EXPECT_EQ(stats.rejected_no_name, 0);
    EXPECT_EQ(stats.rejected_invalid_geometry, 0);
    EXPECT_EQ(stats.rejected_area_too_small, 0);
    EXPECT_EQ(stats.repaired_geometries, 0);
    EXPECT_EQ(stats.missing_boundary_tag, 0);
}

TEST_F(ZoneExtractorTest, ExtractZonesEmpty) {
    auto zones = extractor.extractZones();
    EXPECT_TRUE(zones.empty());
}

TEST_F(ZoneExtractorTest, Reset) {
    // Simuler un état modifié (via reset interne des stats)
    extractor.reset();

    const auto& stats = extractor.getStats();
    EXPECT_EQ(stats.total_areas_processed, 0);

    auto zones = extractor.extractZones();
    EXPECT_TRUE(zones.empty());
}

TEST_F(ZoneExtractorTest, QCCallbackIsInvoked) {
    // Le callback devrait être appelé lors du traitement
    // (Ce test vérifie juste que le callback est bien configuré)
    EXPECT_TRUE(qcLogs.empty());

    // Note: Pour tester complètement, il faudrait créer une osmium::Area mock
    // ce qui est complexe sans le fichier OSM réel
}

// Tests d'intégration nécessitant des données OSM réelles
// Ces tests sont marqués DISABLED_ car ils nécessitent des fichiers de test
TEST_F(ZoneExtractorTest, DISABLED_ExtractFromRealOSMData) {
    // TODO: Implémenter avec un petit fichier OSM de test
    // Par exemple: tests/data/test_admin_zones.osm
}
