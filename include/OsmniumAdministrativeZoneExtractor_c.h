#ifndef OSMNIUM_ADMINISTRATIVE_ZONE_EXTRACTOR_C_H
#define OSMNIUM_ADMINISTRATIVE_ZONE_EXTRACTOR_C_H

#include "AdministrativeZone_s.h"

#include <vector>
#include <functional>

#include <osmium/handler.hpp>
#include <osmium/osm/area.hpp>
#include <osmium/geom/wkb.hpp>

namespace osm {

/**
 * @brief Extracteur de zones administratives OSM
 *
 * Utilise osmium::area::Assembler pour assembler automatiquement
 * les multipolygones à partir des relations et ways.
 * Conversion vers OGRGeometry via WKB (Well-Known Binary).
 *
 * Usage:
 * @code
 * osmium::area::Assembler::config_type assembler_config;
 * osmium::area::MultipolygonManager<osmium::area::Assembler> mp_manager{assembler_config};
 *
 * // Pass 1: relations
 * osmium::relations::read_relations(input, mp_manager);
 *
 * // Pass 2: assemble areas
 * OsmniumAdministrativeZoneExtractor_c extractor;
 * osmium::apply(input, mp_manager.handler([&extractor](const osmium::Area& area) {
 *     extractor.area(area);
 * }));
 *
 * auto zones = extractor.extractZones();
 * @endcode
 */
class OsmniumAdministrativeZoneExtractor_c : public osmium::handler::Handler {
public:
    using ZoneContainer = std::vector<AdministrativeZone_s>;

    /**
     * @brief Callback pour logging QC
     * @param level Niveau (0=INFO, 1=WARNING, 2=ERROR)
     * @param message Message de log
     */
    using QCLogCallback = std::function<void(int level, const std::string& message)>;

    /**
     * @brief Statistiques d'extraction
     */
    struct Stats {
        size_t total_areas_processed = 0;
        size_t valid_zones_extracted = 0;
        size_t rejected_no_admin_level = 0;
        size_t rejected_no_name = 0;
        size_t rejected_invalid_geometry = 0;
        size_t rejected_area_too_small = 0;
        size_t repaired_geometries = 0;
        size_t missing_boundary_tag = 0;
    };

    /**
     * @brief Constructeur
     */
    OsmniumAdministrativeZoneExtractor_c();

    /**
     * @brief Destructeur
     */
    ~OsmniumAdministrativeZoneExtractor_c() = default;

    // Non copiable, non déplaçable (handler actif)
    OsmniumAdministrativeZoneExtractor_c(const OsmniumAdministrativeZoneExtractor_c&) = delete;
    OsmniumAdministrativeZoneExtractor_c& operator=(const OsmniumAdministrativeZoneExtractor_c&) = delete;
    OsmniumAdministrativeZoneExtractor_c(OsmniumAdministrativeZoneExtractor_c&&) = delete;
    OsmniumAdministrativeZoneExtractor_c& operator=(OsmniumAdministrativeZoneExtractor_c&&) = delete;

    /**
     * @brief Handler appelé par osmium pour chaque Area assemblée
     * @param area Zone assemblée (relation ou way fermé)
     */
    void area(const osmium::Area& area);

    /**
     * @brief Récupère les zones extraites (transfert ownership)
     * @return Vecteur de zones administratives
     */
    ZoneContainer extractZones() { return std::move(m_Zones); }

    /**
     * @brief Récupère les statistiques d'extraction
     * @return Référence constante aux statistiques
     */
    const Stats& getStats() const { return m_Stats; }

    /**
     * @brief Définit le callback de logging QC
     * @param callback Fonction de callback
     */
    void setQCLogCallback(QCLogCallback callback) { m_QCLogCallback = std::move(callback); }

    /**
     * @brief Réinitialise l'extracteur pour une nouvelle extraction
     */
    void reset();

private:
    /**
     * @brief Convertit une osmium::Area en OGRGeometry via WKB
     * @param area Zone osmium assemblée
     * @return Pointeur OGRGeometry (ownership transféré) ou nullptr si échec
     */
    std::unique_ptr<OGRGeometry> convertAreaToOGR(const osmium::Area& area);

    /**
     * @brief Valide et répare si nécessaire une géométrie
     * @param geom Géométrie à valider (modifiée in-place si réparée)
     * @param zone Zone pour flags QC
     * @return true si géométrie valide (ou réparée avec succès)
     */
    bool validateAndRepairGeometry(std::unique_ptr<OGRGeometry>& geom, AdministrativeZone_s& zone);

    /**
     * @brief Extrait les métadonnées OSM d'une Area
     * @param area Zone osmium
     * @param zone Structure à remplir
     * @return true si zone administrative valide (admin_level + name présents)
     */
    bool extractMetadata(const osmium::Area& area, AdministrativeZone_s& zone);

    /**
     * @brief Log un message QC
     * @param level Niveau (0=INFO, 1=WARNING, 2=ERROR)
     * @param message Message
     */
    void logQC(int level, const std::string& message);

    osmium::geom::WKBFactory<> m_WKBFactory;  ///< Factory pour conversion WKB
    ZoneContainer m_Zones;                    ///< Zones extraites
    Stats m_Stats;                            ///< Statistiques
    QCLogCallback m_QCLogCallback;            ///< Callback logging (optionnel)
};

} // namespace osm

#endif // OSMNIUM_ADMINISTRATIVE_ZONE_EXTRACTOR_C_H
