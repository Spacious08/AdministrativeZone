#ifndef ADMINISTRATIVE_ZONE_MANAGER_C_H
#define ADMINISTRATIVE_ZONE_MANAGER_C_H

#include "AdministrativeZone_s.h"

#include <vector>
#include <map>
#include <unordered_map>
#include <functional>
#include <memory>

#include <ogr_geometry.h>
#include <ogrsf_frmts.h>

namespace osm {

/**
 * @brief Interface pour un segment routable
 *
 * Interface minimale pour l'association segment-zone.
 * À adapter selon l'interface Segment_i existante du projet.
 */
class IRoutableSegment {
public:
    virtual ~IRoutableSegment() = default;
    virtual double getOriginLon() const = 0;
    virtual double getOriginLat() const = 0;
    virtual double getDestinationLon() const = 0;
    virtual double getDestinationLat() const = 0;
};

/**
 * @brief Gestionnaire de zones administratives
 *
 * Responsabilités:
 * - Stockage et indexation spatiale des zones
 * - Construction de la hiérarchie parent/enfant
 * - Association des segments routables aux zones
 * - Mapping des admin_level OSM vers niveaux système (1-5)
 *
 * Algorithme hiérarchie:
 *   parent(B) = argmax { level(A) : A contient B ET level(A) < level(B) }
 *
 * Usage:
 * @code
 * AdministrativeZoneManager_c manager;
 * manager.loadZones(extractor.extractZones());
 * manager.buildHierarchy();
 *
 * // Association segment
 * const auto* zone = manager.findZoneForSegment(segment);
 * auto hierarchy = manager.getHierarchy(zone);
 * @endcode
 */
class AdministrativeZoneManager_c {
public:
    /**
     * @brief Callback pour logging QC
     */
    using QCLogCallback = std::function<void(int level, const std::string& message)>;

    /**
     * @brief Statistiques de construction hiérarchie
     */
    struct HierarchyStats {
        size_t total_zones = 0;
        size_t zones_with_parent = 0;
        size_t orphan_zones = 0;
        size_t root_zones = 0;  ///< level 2 sans parent = normal
        std::map<int, size_t> zones_per_level;  ///< Distribution par admin_level
    };

    /**
     * @brief Constructeur
     */
    AdministrativeZoneManager_c();

    /**
     * @brief Destructeur
     */
    ~AdministrativeZoneManager_c();

    // Non copiable, non déplaçable
    AdministrativeZoneManager_c(const AdministrativeZoneManager_c&) = delete;
    AdministrativeZoneManager_c& operator=(const AdministrativeZoneManager_c&) = delete;
    AdministrativeZoneManager_c(AdministrativeZoneManager_c&&) = delete;
    AdministrativeZoneManager_c& operator=(AdministrativeZoneManager_c&&) = delete;

    /**
     * @brief Charge les zones extraites
     * @param zones Vecteur de zones (ownership transféré)
     */
    void loadZones(std::vector<AdministrativeZone_s>&& zones);

    /**
     * @brief Construit la hiérarchie parent/enfant
     *
     * Algorithme batch par level (11→10→...→2).
     * Utilise l'axiome: parent(B) = argmax{level(A) : A contient B ET level(A) < level(B)}
     *
     * @pre loadZones() doit avoir été appelé
     */
    void buildHierarchy();

    /**
     * @brief Trouve la zone la plus fine contenant un segment
     * @param segment Segment routable
     * @return Pointeur vers la zone (nullptr si aucune trouvée)
     */
    const AdministrativeZone_s* findZoneForSegment(const IRoutableSegment& segment) const;

    /**
     * @brief Trouve la zone la plus fine contenant un point
     * @param lon Longitude
     * @param lat Latitude
     * @return Pointeur vers la zone (nullptr si aucune trouvée)
     */
    const AdministrativeZone_s* findZoneForPoint(double lon, double lat) const;

    /**
     * @brief Récupère la hiérarchie complète d'une zone (max 5 niveaux)
     * @param zone Zone de départ (la plus fine)
     * @return Vecteur des zones du plus fin au plus grossier
     */
    std::vector<const AdministrativeZone_s*> getHierarchy(const AdministrativeZone_s* zone) const;

    /**
     * @brief Récupère une zone par son OSM ID
     * @param osm_id ID OSM de la zone
     * @return Pointeur vers la zone (nullptr si non trouvée)
     */
    const AdministrativeZone_s* getZoneByOsmId(int64_t osm_id) const;

    /**
     * @brief Récupère toutes les zones d'un niveau admin donné
     * @param admin_level Niveau administratif OSM (2-11)
     * @return Vecteur de pointeurs vers les zones
     */
    std::vector<const AdministrativeZone_s*> getZonesByLevel(int admin_level) const;

    /**
     * @brief Récupère le nombre total de zones
     */
    size_t getZoneCount() const { return m_Zones.size(); }

    /**
     * @brief Récupère les statistiques de hiérarchie
     */
    const HierarchyStats& getHierarchyStats() const { return m_HierarchyStats; }

    /**
     * @brief Définit le callback de logging QC
     */
    void setQCLogCallback(QCLogCallback callback) { m_QCLogCallback = std::move(callback); }

    /**
     * @brief Vérifie si la hiérarchie a été construite
     */
    bool isHierarchyBuilt() const { return m_HierarchyBuilt; }

private:
    /**
     * @brief Construit l'index spatial R-Tree
     */
    void buildSpatialIndex();

    /**
     * @brief Détruit l'index spatial
     */
    void destroySpatialIndex();

    /**
     * @brief Test de containment avec tolérance
     * @param container Zone conteneur potentiel
     * @param contained Zone contenue potentielle
     * @return true si contained est dans container (avec tolérance 1%)
     */
    bool isContainedWithTolerance(
        const AdministrativeZone_s& container,
        const AdministrativeZone_s& contained) const;

    /**
     * @brief Calcule le point milieu d'un segment
     */
    OGRPoint computeMidpoint(const IRoutableSegment& segment) const;

    /**
     * @brief Query le R-Tree pour trouver les zones candidates
     * @param envelope Enveloppe de recherche
     * @return Indices des zones candidates
     */
    std::vector<size_t> querySpatialIndex(const OGREnvelope& envelope) const;

    /**
     * @brief Mappe les admin_level OSM vers les niveaux système (1-5)
     *
     * Mapping bottom-up dynamique basé sur les levels présents.
     */
    void computeSystemLevels();

    /**
     * @brief Log un message QC
     */
    void logQC(int level, const std::string& message) const;

    // Stockage des zones
    std::vector<AdministrativeZone_s> m_Zones;

    // Index OSM ID → position dans m_Zones
    std::unordered_map<int64_t, size_t> m_OsmIdToIndex;

    // Zones groupées par admin_level
    std::map<int, std::vector<size_t>> m_ZonesByLevel;

    // Index spatial (GDALDataset en mémoire avec R-Tree)
    GDALDataset* m_SpatialIndexDS = nullptr;
    OGRLayer* m_SpatialIndexLayer = nullptr;

    // Statistiques
    HierarchyStats m_HierarchyStats;

    // État
    bool m_HierarchyBuilt = false;

    // Callback logging
    QCLogCallback m_QCLogCallback;
};

} // namespace osm

#endif // ADMINISTRATIVE_ZONE_MANAGER_C_H
