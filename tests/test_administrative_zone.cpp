/**
 * @file test_administrative_zone.cpp
 * @brief Tests unitaires pour AdministrativeZone_s
 */

#include <gtest/gtest.h>
#include "AdministrativeZone_s.h"

using namespace osm;

class AdministrativeZoneTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Setup commun
    }
};

TEST_F(AdministrativeZoneTest, DefaultConstruction) {
    AdministrativeZone_s zone;

    EXPECT_EQ(zone.osm_id, 0);
    EXPECT_TRUE(zone.name.empty());
    EXPECT_EQ(zone.admin_level, 0);
    EXPECT_FALSE(zone.is_from_relation);
    EXPECT_EQ(zone.geometry, nullptr);
    EXPECT_EQ(zone.prepared, nullptr);
    EXPECT_EQ(zone.parent_osm_id, 0);
    EXPECT_FALSE(zone.is_orphan);
    EXPECT_EQ(zone.system_level, 0);
    EXPECT_EQ(zone.area_m2, 0.0);
    EXPECT_FALSE(zone.boundary_tag_missing);
    EXPECT_FALSE(zone.geometry_was_repaired);
}

TEST_F(AdministrativeZoneTest, MoveConstruction) {
    AdministrativeZone_s zone1;
    zone1.osm_id = 12345;
    zone1.name = "Test Zone";
    zone1.admin_level = 8;

    AdministrativeZone_s zone2 = std::move(zone1);

    EXPECT_EQ(zone2.osm_id, 12345);
    EXPECT_EQ(zone2.name, "Test Zone");
    EXPECT_EQ(zone2.admin_level, 8);
}

TEST_F(AdministrativeZoneTest, IsRootMethod) {
    AdministrativeZone_s zone;

    // Racine normale: pas de parent, pas orphelin
    zone.parent_osm_id = 0;
    zone.is_orphan = false;
    EXPECT_TRUE(zone.isRoot());

    // Avec parent: pas une racine
    zone.parent_osm_id = 123;
    zone.is_orphan = false;
    EXPECT_FALSE(zone.isRoot());

    // Orphelin: pas une racine (même si pas de parent)
    zone.parent_osm_id = 0;
    zone.is_orphan = true;
    EXPECT_FALSE(zone.isRoot());
}

TEST_F(AdministrativeZoneTest, PrepareGeometryWithNullGeometry) {
    AdministrativeZone_s zone;
    EXPECT_FALSE(zone.prepareGeometry());
}

TEST_F(AdministrativeZoneTest, PrepareGeometryWithValidGeometry) {
    AdministrativeZone_s zone;

    // Créer un polygone simple (carré)
    OGRPolygon* poly = new OGRPolygon();
    OGRLinearRing ring;
    ring.addPoint(0, 0);
    ring.addPoint(1, 0);
    ring.addPoint(1, 1);
    ring.addPoint(0, 1);
    ring.addPoint(0, 0);
    poly->addRing(&ring);

    zone.geometry.reset(poly);

    EXPECT_TRUE(zone.prepareGeometry());
    EXPECT_NE(zone.prepared, nullptr);
}

// Tests des constantes de configuration
TEST(AdminZoneConfigTest, ConfigValues) {
    EXPECT_DOUBLE_EQ(AdminZoneConfig::GAP_TOLERANCE_M, 0.5);
    EXPECT_DOUBLE_EQ(AdminZoneConfig::AREA_REJECT_M2, 100.0);
    EXPECT_DOUBLE_EQ(AdminZoneConfig::AREA_WARNING_M2, 50000.0);
    EXPECT_DOUBLE_EQ(AdminZoneConfig::CONTAINMENT_TOLERANCE, 0.01);
    EXPECT_DOUBLE_EQ(AdminZoneConfig::BUFFER_FALLBACK_M, 10.0);

    EXPECT_EQ(AdminZoneConfig::MAX_SYSTEM_LEVELS, 5);
    EXPECT_EQ(AdminZoneConfig::MIN_ADMIN_LEVEL, 2);
    EXPECT_EQ(AdminZoneConfig::MAX_ADMIN_LEVEL, 11);
}
