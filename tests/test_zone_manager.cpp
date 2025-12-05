/**
 * @file test_zone_manager.cpp
 * @brief Tests unitaires pour AdministrativeZoneManager_c
 */

#include <gtest/gtest.h>
#include "AdministrativeZoneManager_c.h"

using namespace osm;

class ZoneManagerTest : public ::testing::Test {
protected:
    AdministrativeZoneManager_c manager;
    std::vector<std::string> qcLogs;

    void SetUp() override {
        qcLogs.clear();
        manager.setQCLogCallback([this](int level, const std::string& msg) {
            qcLogs.push_back("[" + std::to_string(level) + "] " + msg);
        });
    }

    /**
     * @brief Crée une zone de test avec un polygone simple
     */
    AdministrativeZone_s createTestZone(
        int64_t osm_id,
        const std::string& name,
        int admin_level,
        double minX, double minY, double maxX, double maxY)
    {
        AdministrativeZone_s zone;
        zone.osm_id = osm_id;
        zone.name = name;
        zone.admin_level = admin_level;
        zone.is_from_relation = true;

        // Créer un polygone rectangulaire
        OGRPolygon* poly = new OGRPolygon();
        OGRLinearRing ring;
        ring.addPoint(minX, minY);
        ring.addPoint(maxX, minY);
        ring.addPoint(maxX, maxY);
        ring.addPoint(minX, maxY);
        ring.addPoint(minX, minY);
        poly->addRing(&ring);

        zone.geometry.reset(poly);
        zone.area_m2 = zone.geometry->get_Area();
        zone.prepareGeometry();

        return zone;
    }
};

TEST_F(ZoneManagerTest, InitialState) {
    EXPECT_EQ(manager.getZoneCount(), 0);
    EXPECT_FALSE(manager.isHierarchyBuilt());
}

TEST_F(ZoneManagerTest, LoadEmptyZones) {
    std::vector<AdministrativeZone_s> zones;
    manager.loadZones(std::move(zones));

    EXPECT_EQ(manager.getZoneCount(), 0);
}

TEST_F(ZoneManagerTest, LoadSingleZone) {
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(123, "Test Country", 2, 0, 0, 10, 10));

    manager.loadZones(std::move(zones));

    EXPECT_EQ(manager.getZoneCount(), 1);

    const auto* zone = manager.getZoneByOsmId(123);
    ASSERT_NE(zone, nullptr);
    EXPECT_EQ(zone->name, "Test Country");
    EXPECT_EQ(zone->admin_level, 2);
}

TEST_F(ZoneManagerTest, LoadMultipleZones) {
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(1, "Country", 2, 0, 0, 100, 100));
    zones.push_back(createTestZone(2, "Region", 4, 10, 10, 50, 50));
    zones.push_back(createTestZone(3, "City", 8, 20, 20, 30, 30));

    manager.loadZones(std::move(zones));

    EXPECT_EQ(manager.getZoneCount(), 3);

    auto level2Zones = manager.getZonesByLevel(2);
    EXPECT_EQ(level2Zones.size(), 1);

    auto level8Zones = manager.getZonesByLevel(8);
    EXPECT_EQ(level8Zones.size(), 1);
}

TEST_F(ZoneManagerTest, BuildHierarchySimple) {
    // Créer une hiérarchie simple: Country > Region > City
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(1, "Country", 2, 0, 0, 100, 100));
    zones.push_back(createTestZone(2, "Region", 4, 10, 10, 50, 50));
    zones.push_back(createTestZone(3, "City", 8, 20, 20, 30, 30));

    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    EXPECT_TRUE(manager.isHierarchyBuilt());

    // Vérifier la hiérarchie
    const auto* city = manager.getZoneByOsmId(3);
    ASSERT_NE(city, nullptr);
    EXPECT_EQ(city->parent_osm_id, 2);  // Parent = Region

    const auto* region = manager.getZoneByOsmId(2);
    ASSERT_NE(region, nullptr);
    EXPECT_EQ(region->parent_osm_id, 1);  // Parent = Country

    const auto* country = manager.getZoneByOsmId(1);
    ASSERT_NE(country, nullptr);
    EXPECT_EQ(country->parent_osm_id, 0);  // Racine

    // Vérifier les stats
    const auto& stats = manager.getHierarchyStats();
    EXPECT_EQ(stats.total_zones, 3);
    EXPECT_EQ(stats.zones_with_parent, 2);
    EXPECT_EQ(stats.root_zones, 1);
    EXPECT_EQ(stats.orphan_zones, 0);
}

TEST_F(ZoneManagerTest, GetHierarchy) {
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(1, "Country", 2, 0, 0, 100, 100));
    zones.push_back(createTestZone(2, "Region", 4, 10, 10, 50, 50));
    zones.push_back(createTestZone(3, "City", 8, 20, 20, 30, 30));

    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    const auto* city = manager.getZoneByOsmId(3);
    auto hierarchy = manager.getHierarchy(city);

    EXPECT_EQ(hierarchy.size(), 3);
    EXPECT_EQ(hierarchy[0]->name, "City");
    EXPECT_EQ(hierarchy[1]->name, "Region");
    EXPECT_EQ(hierarchy[2]->name, "Country");
}

TEST_F(ZoneManagerTest, FindZoneForPointInside) {
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(1, "Country", 2, 0, 0, 100, 100));
    zones.push_back(createTestZone(2, "City", 8, 40, 40, 60, 60));

    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Point dans la ville
    const auto* zone = manager.findZoneForPoint(50, 50);
    ASSERT_NE(zone, nullptr);
    EXPECT_EQ(zone->name, "City");  // Zone la plus fine

    // Point dans le pays mais pas la ville
    zone = manager.findZoneForPoint(10, 10);
    ASSERT_NE(zone, nullptr);
    EXPECT_EQ(zone->name, "Country");
}

TEST_F(ZoneManagerTest, FindZoneForPointOutside) {
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(1, "Country", 2, 0, 0, 100, 100));

    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Point en dehors
    const auto* zone = manager.findZoneForPoint(200, 200);
    EXPECT_EQ(zone, nullptr);
}

TEST_F(ZoneManagerTest, OrphanZone) {
    // Zone de niveau 6 sans parent de niveau inférieur
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(1, "Orphan Region", 6, 0, 0, 10, 10));

    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    const auto* zone = manager.getZoneByOsmId(1);
    ASSERT_NE(zone, nullptr);
    EXPECT_TRUE(zone->is_orphan);
    EXPECT_EQ(zone->parent_osm_id, 0);

    const auto& stats = manager.getHierarchyStats();
    EXPECT_EQ(stats.orphan_zones, 1);
}

TEST_F(ZoneManagerTest, GetZonesByLevelEmpty) {
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(1, "Country", 2, 0, 0, 100, 100));

    manager.loadZones(std::move(zones));

    auto level5Zones = manager.getZonesByLevel(5);
    EXPECT_TRUE(level5Zones.empty());
}

TEST_F(ZoneManagerTest, GetZoneByOsmIdNotFound) {
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(1, "Country", 2, 0, 0, 100, 100));

    manager.loadZones(std::move(zones));

    const auto* zone = manager.getZoneByOsmId(999);
    EXPECT_EQ(zone, nullptr);
}

// Test de l'interface IRoutableSegment
class MockSegment : public IRoutableSegment {
public:
    MockSegment(double oLon, double oLat, double dLon, double dLat)
        : m_OriginLon(oLon), m_OriginLat(oLat)
        , m_DestLon(dLon), m_DestLat(dLat) {}

    double getOriginLon() const override { return m_OriginLon; }
    double getOriginLat() const override { return m_OriginLat; }
    double getDestinationLon() const override { return m_DestLon; }
    double getDestinationLat() const override { return m_DestLat; }

private:
    double m_OriginLon, m_OriginLat;
    double m_DestLon, m_DestLat;
};

TEST_F(ZoneManagerTest, FindZoneForSegment) {
    std::vector<AdministrativeZone_s> zones;
    zones.push_back(createTestZone(1, "Country", 2, 0, 0, 100, 100));
    zones.push_back(createTestZone(2, "City", 8, 40, 40, 60, 60));

    manager.loadZones(std::move(zones));
    manager.buildHierarchy();

    // Segment dont le milieu est dans la ville
    MockSegment segment(45, 45, 55, 55);  // Milieu = (50, 50)

    const auto* zone = manager.findZoneForSegment(segment);
    ASSERT_NE(zone, nullptr);
    EXPECT_EQ(zone->name, "City");
}
