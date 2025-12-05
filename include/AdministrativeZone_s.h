#ifndef ADMINISTRATIVE_ZONE_S_H
#define ADMINISTRATIVE_ZONE_S_H

#include <cstdint>
#include <string>
#include <memory>

#include <ogr_geometry.h>
#include <ogr_api.h>

namespace osm {

/**
 * @brief Configuration et seuils pour les zones administratives
 */
namespace AdminZoneConfig {
    // Seuils de validation
    constexpr double GAP_TOLERANCE_M = 0.5;          ///< Tolérance gap assemblage
    constexpr double AREA_REJECT_M2 = 100.0;         ///< Aire minimum (rejet si <)
    constexpr double AREA_WARNING_M2 = 50000.0;      ///< Seuil warning QC
    constexpr double CONTAINMENT_TOLERANCE = 0.01;   ///< 1% tolérance containment
    constexpr double BUFFER_FALLBACK_M = 10.0;       ///< Buffer pour fallback

    // Contraintes système
    constexpr int MAX_SYSTEM_LEVELS = 5;
    constexpr int MIN_ADMIN_LEVEL = 2;
    constexpr int MAX_ADMIN_LEVEL = 11;
}

/**
 * @brief Deleter personnalisé pour OGRPreparedGeometry
 */
struct OGRPreparedGeometryDeleter {
    void operator()(OGRPreparedGeometry* p) const {
        if (p) {
            OGRDestroyPreparedGeometry(p);
        }
    }
};

using OGRPreparedGeometryPtr = std::unique_ptr<OGRPreparedGeometry, OGRPreparedGeometryDeleter>;

/**
 * @brief Zone administrative extraite d'OSM
 *
 * Contient la géométrie, les métadonnées et les informations
 * hiérarchiques d'une zone administrative.
 */
struct AdministrativeZone_s {
    // === Identité OSM ===
    int64_t osm_id = 0;          ///< ID OSM (relation ou way)
    std::string name;            ///< Tag 'name' (obligatoire)
    int admin_level = 0;         ///< Tag 'admin_level' (2-11)
    bool is_from_relation = false; ///< true = relation, false = way fermé

    // === Géométrie ===
    std::unique_ptr<OGRGeometry> geometry;   ///< Polygone/MultiPolygone
    OGRPreparedGeometryPtr prepared;         ///< Géométrie préparée pour tests rapides

    // === Hiérarchie (calculée) ===
    int64_t parent_osm_id = 0;   ///< OSM ID du parent direct (0 = racine)
    bool is_orphan = false;      ///< true si aucun parent trouvé (level > 2)
    int system_level = 0;        ///< Niveau système mappé (1-5)

    // === Métriques et QC ===
    double area_m2 = 0.0;                ///< Aire en m² (calculée)
    bool boundary_tag_missing = false;   ///< QC: boundary=administrative absent
    bool geometry_was_repaired = false;  ///< QC: MakeValid() appliqué

    // === Constructeurs ===
    AdministrativeZone_s() = default;

    // Move only (OGRGeometry non copiable)
    AdministrativeZone_s(AdministrativeZone_s&&) = default;
    AdministrativeZone_s& operator=(AdministrativeZone_s&&) = default;

    // Non copiable
    AdministrativeZone_s(const AdministrativeZone_s&) = delete;
    AdministrativeZone_s& operator=(const AdministrativeZone_s&) = delete;

    /**
     * @brief Prépare la géométrie pour tests spatiaux rapides
     * @return true si préparation réussie
     */
    bool prepareGeometry() {
        if (!geometry) {
            return false;
        }
        prepared.reset(OGRCreatePreparedGeometry(geometry.get()));
        return prepared != nullptr;
    }

    /**
     * @brief Vérifie si la zone est une racine (pas de parent)
     */
    bool isRoot() const {
        return parent_osm_id == 0 && !is_orphan;
    }
};

} // namespace osm

#endif // ADMINISTRATIVE_ZONE_S_H
