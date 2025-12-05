#include "OsmniumAdministrativeZoneExtractor_c.h"

#include <cstring>
#include <cstdlib>
#include <sstream>

#include <ogr_geometry.h>
#include <ogr_api.h>

namespace osm {

// Niveaux de log QC
namespace QCLevel {
    constexpr int INFO = 0;
    constexpr int WARNING = 1;
    constexpr int ERROR = 2;
}

OsmniumAdministrativeZoneExtractor_c::OsmniumAdministrativeZoneExtractor_c()
    : m_WKBFactory{}
    , m_Zones{}
    , m_Stats{}
    , m_QCLogCallback{nullptr}
{
    // Réserver de l'espace pour éviter les réallocations fréquentes
    m_Zones.reserve(10000);
}

void OsmniumAdministrativeZoneExtractor_c::reset() {
    m_Zones.clear();
    m_Zones.reserve(10000);
    m_Stats = Stats{};
}

void OsmniumAdministrativeZoneExtractor_c::area(const osmium::Area& area) {
    m_Stats.total_areas_processed++;

    AdministrativeZone_s zone;

    // 1. Extraire métadonnées et vérifier si zone administrative valide
    if (!extractMetadata(area, zone)) {
        return;  // Stats déjà mises à jour dans extractMetadata
    }

    // 2. Convertir géométrie via WKB
    auto geometry = convertAreaToOGR(area);
    if (!geometry) {
        m_Stats.rejected_invalid_geometry++;
        logQC(QCLevel::WARNING,
              "Zone " + std::to_string(zone.osm_id) + " (" + zone.name + "): conversion WKB échouée");
        return;
    }

    // 3. Valider et réparer si nécessaire
    if (!validateAndRepairGeometry(geometry, zone)) {
        m_Stats.rejected_invalid_geometry++;
        logQC(QCLevel::WARNING,
              "Zone " + std::to_string(zone.osm_id) + " (" + zone.name + "): géométrie invalide non réparable");
        return;
    }

    // Transférer ownership
    zone.geometry = std::move(geometry);

    // 4. Calculer aire et vérifier seuil
    zone.area_m2 = zone.geometry->get_Area();

    if (zone.area_m2 < AdminZoneConfig::AREA_REJECT_M2) {
        m_Stats.rejected_area_too_small++;
        logQC(QCLevel::INFO,
              "Zone " + std::to_string(zone.osm_id) + " (" + zone.name + "): aire trop petite (" +
              std::to_string(zone.area_m2) + " m² < " + std::to_string(AdminZoneConfig::AREA_REJECT_M2) + " m²)");
        return;
    }

    // Warning si aire suspecte
    if (zone.area_m2 < AdminZoneConfig::AREA_WARNING_M2) {
        logQC(QCLevel::WARNING,
              "Zone " + std::to_string(zone.osm_id) + " (" + zone.name + "): aire suspecte (" +
              std::to_string(zone.area_m2) + " m²)");
    }

    // 5. Préparer géométrie pour tests spatiaux rapides
    zone.prepareGeometry();

    m_Stats.valid_zones_extracted++;
    m_Zones.push_back(std::move(zone));
}

bool OsmniumAdministrativeZoneExtractor_c::extractMetadata(
    const osmium::Area& area,
    AdministrativeZone_s& zone)
{
    const osmium::TagList& tags = area.tags();

    // Vérifier admin_level (obligatoire pour zone administrative)
    const char* admin_level_str = tags.get_value_by_key("admin_level");
    if (!admin_level_str) {
        m_Stats.rejected_no_admin_level++;
        return false;  // Pas une zone administrative
    }

    int admin_level = std::atoi(admin_level_str);
    if (admin_level < AdminZoneConfig::MIN_ADMIN_LEVEL ||
        admin_level > AdminZoneConfig::MAX_ADMIN_LEVEL) {
        m_Stats.rejected_no_admin_level++;
        return false;
    }

    // Nom (obligatoire)
    const char* name = tags.get_value_by_key("name");
    if (!name || name[0] == '\0') {
        m_Stats.rejected_no_name++;
        return false;  // Zone sans nom rejetée
    }

    // Remplir métadonnées
    zone.osm_id = area.orig_id();
    zone.is_from_relation = !area.from_way();
    zone.admin_level = admin_level;
    zone.name = name;

    // QC: vérifier boundary tag
    const char* boundary = tags.get_value_by_key("boundary");
    if (!boundary || std::strcmp(boundary, "administrative") != 0) {
        zone.boundary_tag_missing = true;
        m_Stats.missing_boundary_tag++;
        logQC(QCLevel::WARNING,
              "Zone " + std::to_string(zone.osm_id) + " (" + zone.name +
              "): tag boundary=administrative manquant");
    }

    return true;
}

std::unique_ptr<OGRGeometry> OsmniumAdministrativeZoneExtractor_c::convertAreaToOGR(
    const osmium::Area& area)
{
    try {
        // Conversion osmium::Area → WKB via factory
        std::string wkb = m_WKBFactory.create_multipolygon(area);

        if (wkb.empty()) {
            return nullptr;
        }

        // Conversion WKB → OGRGeometry
        OGRGeometry* geom = nullptr;
        OGRErr err = OGRGeometryFactory::createFromWkb(
            wkb.data(),
            nullptr,  // SRS (coordonnées WGS84 par défaut)
            &geom,
            static_cast<int>(wkb.size())
        );

        if (err != OGRERR_NONE || geom == nullptr) {
            return nullptr;
        }

        return std::unique_ptr<OGRGeometry>(geom);

    } catch (const osmium::geometry_error& e) {
        // Erreur de géométrie osmium (topologie invalide, etc.)
        return nullptr;
    } catch (const std::exception& e) {
        // Autres erreurs
        return nullptr;
    }
}

bool OsmniumAdministrativeZoneExtractor_c::validateAndRepairGeometry(
    std::unique_ptr<OGRGeometry>& geom,
    AdministrativeZone_s& zone)
{
    if (!geom) {
        return false;
    }

    // Vérifier si la géométrie est valide
    if (geom->IsValid()) {
        return true;
    }

    // Tenter de réparer avec MakeValid()
    OGRGeometry* repaired = geom->MakeValid();
    if (!repaired) {
        return false;
    }

    // Vérifier que la réparation a produit une géométrie valide
    if (!repaired->IsValid()) {
        OGRGeometryFactory::destroyGeometry(repaired);
        return false;
    }

    // Vérifier que c'est toujours un polygone/multipolygone
    OGRwkbGeometryType type = wkbFlatten(repaired->getGeometryType());
    if (type != wkbPolygon && type != wkbMultiPolygon) {
        OGRGeometryFactory::destroyGeometry(repaired);
        return false;
    }

    // Remplacer la géométrie par la version réparée
    geom.reset(repaired);
    zone.geometry_was_repaired = true;
    m_Stats.repaired_geometries++;

    logQC(QCLevel::INFO,
          "Zone " + std::to_string(zone.osm_id) + " (" + zone.name + "): géométrie réparée avec MakeValid()");

    return true;
}

void OsmniumAdministrativeZoneExtractor_c::logQC(int level, const std::string& message) {
    if (m_QCLogCallback) {
        m_QCLogCallback(level, message);
    }
}

} // namespace osm
