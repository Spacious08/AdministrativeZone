#include "AdministrativeZoneManager_c.h"

#include <algorithm>
#include <sstream>
#include <cmath>

#include <ogr_api.h>
#include <ogr_geometry.h>
#include <ogrsf_frmts.h>

namespace osm {

namespace QCLevel {
    constexpr int INFO = 0;
    constexpr int WARNING = 1;
    constexpr int ERROR = 2;
}

AdministrativeZoneManager_c::AdministrativeZoneManager_c()
    : m_Zones{}
    , m_OsmIdToIndex{}
    , m_ZonesByLevel{}
    , m_SpatialIndexDS{nullptr}
    , m_SpatialIndexLayer{nullptr}
    , m_HierarchyStats{}
    , m_HierarchyBuilt{false}
    , m_QCLogCallback{nullptr}
{
}

AdministrativeZoneManager_c::~AdministrativeZoneManager_c() {
    destroySpatialIndex();
}

void AdministrativeZoneManager_c::loadZones(std::vector<AdministrativeZone_s>&& zones) {
    // Reset état
    m_HierarchyBuilt = false;
    m_HierarchyStats = HierarchyStats{};
    destroySpatialIndex();

    m_Zones = std::move(zones);
    m_OsmIdToIndex.clear();
    m_ZonesByLevel.clear();

    // Construire les index
    m_OsmIdToIndex.reserve(m_Zones.size());

    for (size_t i = 0; i < m_Zones.size(); ++i) {
        const auto& zone = m_Zones[i];

        // Index par OSM ID
        m_OsmIdToIndex[zone.osm_id] = i;

        // Grouper par admin_level
        m_ZonesByLevel[zone.admin_level].push_back(i);
    }

    m_HierarchyStats.total_zones = m_Zones.size();

    // Compter par level
    for (const auto& [level, indices] : m_ZonesByLevel) {
        m_HierarchyStats.zones_per_level[level] = indices.size();
    }

    logQC(QCLevel::INFO, "Chargé " + std::to_string(m_Zones.size()) + " zones administratives");
}

void AdministrativeZoneManager_c::buildHierarchy() {
    if (m_Zones.empty()) {
        m_HierarchyBuilt = true;
        return;
    }

    // 1. Construire index spatial
    buildSpatialIndex();

    // 2. Traiter par level décroissant (fin → grossier)
    // Du level le plus élevé (plus fin) au plus bas (plus grossier)
    for (int level = AdminZoneConfig::MAX_ADMIN_LEVEL;
         level >= AdminZoneConfig::MIN_ADMIN_LEVEL;
         --level)
    {
        auto levelIt = m_ZonesByLevel.find(level);
        if (levelIt == m_ZonesByLevel.end()) {
            continue;
        }

        for (size_t idx : levelIt->second) {
            AdministrativeZone_s& zone = m_Zones[idx];

            // Chercher parent parmi les zones de level inférieur
            const AdministrativeZone_s* bestParent = nullptr;
            int bestParentLevel = -1;

            // Obtenir l'enveloppe de la zone pour query R-Tree
            OGREnvelope envelope;
            zone.geometry->getEnvelope(&envelope);

            // Query R-Tree pour candidates
            std::vector<size_t> candidates = querySpatialIndex(envelope);

            for (size_t candidateIdx : candidates) {
                const AdministrativeZone_s& candidate = m_Zones[candidateIdx];

                // Ignorer si même zone ou level >= zone courante
                if (candidateIdx == idx || candidate.admin_level >= zone.admin_level) {
                    continue;
                }

                // Test de containment
                if (isContainedWithTolerance(candidate, zone)) {
                    // argmax: on veut le level le plus élevé parmi les parents
                    if (candidate.admin_level > bestParentLevel) {
                        bestParent = &candidate;
                        bestParentLevel = candidate.admin_level;
                    }
                }
            }

            // Assigner parent
            if (bestParent) {
                zone.parent_osm_id = bestParent->osm_id;
                m_HierarchyStats.zones_with_parent++;
            } else if (level > AdminZoneConfig::MIN_ADMIN_LEVEL) {
                // Orphelin: level > 2 sans parent
                zone.is_orphan = true;
                m_HierarchyStats.orphan_zones++;
                logQC(QCLevel::WARNING,
                      "Zone orpheline: " + std::to_string(zone.osm_id) +
                      " (" + zone.name + ") level " + std::to_string(level));
            } else {
                // Racine normale (level 2)
                m_HierarchyStats.root_zones++;
            }
        }
    }

    // 3. Calculer les niveaux système (1-5)
    computeSystemLevels();

    m_HierarchyBuilt = true;

    logQC(QCLevel::INFO,
          "Hiérarchie construite: " +
          std::to_string(m_HierarchyStats.zones_with_parent) + " avec parent, " +
          std::to_string(m_HierarchyStats.root_zones) + " racines, " +
          std::to_string(m_HierarchyStats.orphan_zones) + " orphelins");
}

void AdministrativeZoneManager_c::buildSpatialIndex() {
    destroySpatialIndex();

    // Créer un dataset en mémoire
    GDALDriver* memDriver = GetGDALDriverManager()->GetDriverByName("Memory");
    if (!memDriver) {
        logQC(QCLevel::ERROR, "Driver Memory GDAL non disponible");
        return;
    }

    m_SpatialIndexDS = memDriver->Create("", 0, 0, 0, GDT_Unknown, nullptr);
    if (!m_SpatialIndexDS) {
        logQC(QCLevel::ERROR, "Impossible de créer dataset mémoire");
        return;
    }

    // Créer une couche avec index spatial
    m_SpatialIndexLayer = m_SpatialIndexDS->CreateLayer(
        "zones",
        nullptr,  // SRS
        wkbPolygon,
        nullptr   // Options
    );

    if (!m_SpatialIndexLayer) {
        logQC(QCLevel::ERROR, "Impossible de créer couche spatiale");
        GDALClose(m_SpatialIndexDS);
        m_SpatialIndexDS = nullptr;
        return;
    }

    // Ajouter un champ pour stocker l'index
    OGRFieldDefn indexField("zone_idx", OFTInteger64);
    m_SpatialIndexLayer->CreateField(&indexField);

    // Insérer toutes les zones
    for (size_t i = 0; i < m_Zones.size(); ++i) {
        const auto& zone = m_Zones[i];
        if (!zone.geometry) continue;

        OGRFeature* feature = OGRFeature::CreateFeature(m_SpatialIndexLayer->GetLayerDefn());
        feature->SetField("zone_idx", static_cast<GIntBig>(i));
        feature->SetGeometry(zone.geometry.get());

        m_SpatialIndexLayer->CreateFeature(feature);
        OGRFeature::DestroyFeature(feature);
    }
}

void AdministrativeZoneManager_c::destroySpatialIndex() {
    if (m_SpatialIndexDS) {
        GDALClose(m_SpatialIndexDS);
        m_SpatialIndexDS = nullptr;
        m_SpatialIndexLayer = nullptr;
    }
}

std::vector<size_t> AdministrativeZoneManager_c::querySpatialIndex(const OGREnvelope& envelope) const {
    std::vector<size_t> result;

    if (!m_SpatialIndexLayer) {
        // Fallback: retourner tous les indices
        result.reserve(m_Zones.size());
        for (size_t i = 0; i < m_Zones.size(); ++i) {
            result.push_back(i);
        }
        return result;
    }

    // Créer un rectangle pour le filtre spatial
    OGRPolygon filterRect;
    OGRLinearRing ring;
    ring.addPoint(envelope.MinX, envelope.MinY);
    ring.addPoint(envelope.MaxX, envelope.MinY);
    ring.addPoint(envelope.MaxX, envelope.MaxY);
    ring.addPoint(envelope.MinX, envelope.MaxY);
    ring.addPoint(envelope.MinX, envelope.MinY);
    filterRect.addRing(&ring);

    m_SpatialIndexLayer->SetSpatialFilter(&filterRect);
    m_SpatialIndexLayer->ResetReading();

    OGRFeature* feature;
    while ((feature = m_SpatialIndexLayer->GetNextFeature()) != nullptr) {
        GIntBig idx = feature->GetFieldAsInteger64("zone_idx");
        result.push_back(static_cast<size_t>(idx));
        OGRFeature::DestroyFeature(feature);
    }

    m_SpatialIndexLayer->SetSpatialFilter(nullptr);

    return result;
}

bool AdministrativeZoneManager_c::isContainedWithTolerance(
    const AdministrativeZone_s& container,
    const AdministrativeZone_s& contained) const
{
    if (!container.geometry || !contained.geometry) {
        return false;
    }

    // Test rapide avec PreparedGeometry si disponible
    if (container.prepared) {
        if (OGRPreparedGeometryContains(container.prepared.get(), contained.geometry.get())) {
            return true;
        }
    } else {
        if (container.geometry->Contains(contained.geometry.get())) {
            return true;
        }
    }

    // Fallback avec tolérance pour micro-dépassements
    // Calculer la partie de 'contained' qui dépasse 'container'
    std::unique_ptr<OGRGeometry> diff(
        contained.geometry->Difference(container.geometry.get()));

    if (!diff || diff->IsEmpty()) {
        return true;  // Entièrement contenu
    }

    double overflowArea = diff->get_Area();

    // Éviter division par zéro
    if (contained.area_m2 <= 0) {
        return false;
    }

    double ratio = overflowArea / contained.area_m2;

    return ratio < AdminZoneConfig::CONTAINMENT_TOLERANCE;
}

void AdministrativeZoneManager_c::computeSystemLevels() {
    // Pour chaque zone, calculer son niveau système (1-5) basé sur sa hiérarchie
    for (auto& zone : m_Zones) {
        // Remonter la hiérarchie pour compter les niveaux
        std::vector<int> levelChain;
        levelChain.push_back(zone.admin_level);

        int64_t currentParentId = zone.parent_osm_id;
        while (currentParentId != 0 && levelChain.size() < AdminZoneConfig::MAX_SYSTEM_LEVELS) {
            auto it = m_OsmIdToIndex.find(currentParentId);
            if (it == m_OsmIdToIndex.end()) break;

            const auto& parent = m_Zones[it->second];
            levelChain.push_back(parent.admin_level);
            currentParentId = parent.parent_osm_id;
        }

        // Mapping bottom-up: la zone courante est toujours le niveau le plus fin
        // system_level 5 = plus fin, system_level 1 = plus grossier
        int chainSize = static_cast<int>(levelChain.size());
        zone.system_level = std::min(chainSize, AdminZoneConfig::MAX_SYSTEM_LEVELS);
    }
}

const AdministrativeZone_s* AdministrativeZoneManager_c::findZoneForSegment(
    const IRoutableSegment& segment) const
{
    OGRPoint midpoint = computeMidpoint(segment);
    return findZoneForPoint(midpoint.getX(), midpoint.getY());
}

const AdministrativeZone_s* AdministrativeZoneManager_c::findZoneForPoint(
    double lon, double lat) const
{
    OGRPoint point(lon, lat);

    // Construire envelope pour query
    OGREnvelope envelope;
    envelope.MinX = lon;
    envelope.MaxX = lon;
    envelope.MinY = lat;
    envelope.MaxY = lat;

    // Query R-Tree
    std::vector<size_t> candidates = querySpatialIndex(envelope);

    const AdministrativeZone_s* bestZone = nullptr;
    int bestLevel = -1;

    for (size_t idx : candidates) {
        const auto& zone = m_Zones[idx];

        bool contains = false;

        if (zone.prepared) {
            contains = OGRPreparedGeometryContains(zone.prepared.get(), &point);
        } else if (zone.geometry) {
            contains = zone.geometry->Contains(&point);
        }

        if (contains && zone.admin_level > bestLevel) {
            bestZone = &zone;
            bestLevel = zone.admin_level;
        }
    }

    // Fallback si aucune zone trouvée: buffer autour du point
    if (!bestZone && !candidates.empty()) {
        std::unique_ptr<OGRGeometry> buffer(point.Buffer(AdminZoneConfig::BUFFER_FALLBACK_M));

        for (size_t idx : candidates) {
            const auto& zone = m_Zones[idx];
            if (zone.geometry && zone.geometry->Intersects(buffer.get())) {
                if (zone.admin_level > bestLevel) {
                    bestZone = &zone;
                    bestLevel = zone.admin_level;
                }
            }
        }
    }

    return bestZone;
}

OGRPoint AdministrativeZoneManager_c::computeMidpoint(const IRoutableSegment& segment) const {
    double midLon = (segment.getOriginLon() + segment.getDestinationLon()) / 2.0;
    double midLat = (segment.getOriginLat() + segment.getDestinationLat()) / 2.0;
    return OGRPoint(midLon, midLat);
}

std::vector<const AdministrativeZone_s*> AdministrativeZoneManager_c::getHierarchy(
    const AdministrativeZone_s* zone) const
{
    std::vector<const AdministrativeZone_s*> hierarchy;

    if (!zone) {
        return hierarchy;
    }

    hierarchy.push_back(zone);

    int64_t currentParentId = zone->parent_osm_id;
    while (currentParentId != 0 &&
           hierarchy.size() < static_cast<size_t>(AdminZoneConfig::MAX_SYSTEM_LEVELS))
    {
        auto it = m_OsmIdToIndex.find(currentParentId);
        if (it == m_OsmIdToIndex.end()) {
            break;
        }

        const auto* parent = &m_Zones[it->second];
        hierarchy.push_back(parent);
        currentParentId = parent->parent_osm_id;
    }

    return hierarchy;
}

const AdministrativeZone_s* AdministrativeZoneManager_c::getZoneByOsmId(int64_t osm_id) const {
    auto it = m_OsmIdToIndex.find(osm_id);
    if (it == m_OsmIdToIndex.end()) {
        return nullptr;
    }
    return &m_Zones[it->second];
}

std::vector<const AdministrativeZone_s*> AdministrativeZoneManager_c::getZonesByLevel(
    int admin_level) const
{
    std::vector<const AdministrativeZone_s*> result;

    auto it = m_ZonesByLevel.find(admin_level);
    if (it == m_ZonesByLevel.end()) {
        return result;
    }

    result.reserve(it->second.size());
    for (size_t idx : it->second) {
        result.push_back(&m_Zones[idx]);
    }

    return result;
}

void AdministrativeZoneManager_c::logQC(int level, const std::string& message) const {
    if (m_QCLogCallback) {
        m_QCLogCallback(level, message);
    }
}

} // namespace osm
