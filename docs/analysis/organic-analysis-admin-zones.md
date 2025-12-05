# Analyse Organique - Import Zones Administratives OSM

**Date:** 2025-12-04
**Architecte:** Winston
**Projet:** osm

**Document de référence:** [brainstorming-session-2025-12-04.md](./brainstorming-session-2025-12-04.md)

---

## 1. Vue d'ensemble

Ce document décrit l'architecture technique détaillée pour l'import des zones administratives OSM dans le système de réseau routable existant.

### 1.1 Objectifs

- Extraire les zones administratives OSM (relations + ways fermés)
- Construire la hiérarchie spatiale parent/enfant
- Associer chaque segment routable à sa zone administrative la plus fine
- Limiter à 5 niveaux hiérarchiques maximum (contrainte système)

### 1.2 Stack technique

- **Langage:** C++20
- **Parsing OSM:** libosmium (déjà intégré)
- **Géométrie:** GDAL/OGR (déjà intégré)
- **Index spatial:** R-Tree GDAL

---

## 2. Architecture existante

### 2.1 Interface Segment_i

```cpp
class Segment_i {
public:
    virtual int64_t getWayId() const = 0;
    virtual int64_t getOriginNodeId() const = 0;
    virtual int64_t getDestinationNodeId() const = 0;
    virtual double getOriginLon() const = 0;
    virtual double getOriginLat() const = 0;
    virtual double getDestinationLon() const = 0;
    virtual double getDestinationLat() const = 0;
    // ... autres méthodes
};
```

### 2.2 Classe OsmnNetworkReader

Classe existante qui utilise libosmium pour parser les fichiers OSM et construire le réseau routable. La nouvelle fonctionnalité s'intègre dans ce contexte.

---

## 3. Structures de données

### 3.1 AdministrativeZone_s

Structure unifiée contenant toutes les informations d'une zone administrative.

```cpp
#include <cstdint>
#include <string>
#include <memory>
#include <ogr_geometry.h>
#include <ogr_api.h>

/**
 * @brief Zone administrative extraite d'OSM
 *
 * Contient la géométrie, les métadonnées et les informations
 * hiérarchiques d'une zone administrative.
 */
struct AdministrativeZone_s {
    // === Identité OSM ===
    int64_t osm_id;              ///< ID OSM (relation ou way)
    std::string name;            ///< Tag 'name' (obligatoire)
    int admin_level;             ///< Tag 'admin_level' (2-11)
    bool is_from_relation;       ///< true = relation, false = way fermé

    // === Géométrie ===
    std::unique_ptr<OGRGeometry> geometry;           ///< Polygone/MultiPolygone
    std::unique_ptr<OGRPreparedGeometry> prepared;   ///< Géométrie préparée pour tests rapides

    // === Hiérarchie (calculée) ===
    int64_t parent_osm_id = 0;   ///< OSM ID du parent direct (0 = racine)
    bool is_orphan = false;      ///< true si aucun parent trouvé (level > 2)
    int system_level = 0;        ///< Niveau système mappé (1-5)

    // === Métriques et QC ===
    double area_m2 = 0.0;                ///< Aire en m² (calculée)
    bool boundary_tag_missing = false;   ///< QC: boundary=administrative absent
    bool geometry_was_repaired = false;  ///< QC: MakeValid() appliqué
};
```

### 3.2 Constantes et seuils

```cpp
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
```

---

## 4. Classes principales

### 4.1 OsmniumAdministrativeZoneExtractor_c

Extracteur utilisant `osmium::area::Assembler` pour construire les zones à partir des relations et ways OSM.

```cpp
#include <osmium/area/assembler.hpp>
#include <osmium/area/multipolygon_manager.hpp>
#include <osmium/geom/wkb.hpp>
#include <osmium/handler.hpp>
#include <ogr_geometry.h>

/**
 * @brief Extracteur de zones administratives OSM
 *
 * Utilise osmium::area::Assembler pour assembler automatiquement
 * les multipolygones à partir des relations et ways.
 * Conversion vers OGRGeometry via WKB (Well-Known Binary).
 */
class OsmniumAdministrativeZoneExtractor_c : public osmium::handler::Handler {
public:
    using ZoneContainer = std::vector<AdministrativeZone_s>;

    OsmniumAdministrativeZoneExtractor_c();
    ~OsmniumAdministrativeZoneExtractor_c() = default;

    /**
     * @brief Handler appelé par osmium pour chaque Area assemblée
     * @param area Zone assemblée (relation ou way fermé)
     */
    void area(const osmium::Area& area);

    /**
     * @brief Récupère les zones extraites
     * @return Vecteur de zones administratives
     */
    ZoneContainer&& extractZones() { return std::move(m_Zones); }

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

    const Stats& getStats() const { return m_Stats; }

private:
    /**
     * @brief Convertit une osmium::Area en OGRGeometry via WKB
     * @param area Zone osmium assemblée
     * @return Pointeur OGRGeometry (ownership transféré) ou nullptr si échec
     */
    std::unique_ptr<OGRGeometry> convertAreaToOGR(const osmium::Area& area);

    /**
     * @brief Valide et répare si nécessaire une géométrie
     * @param geom Géométrie à valider
     * @param zone Zone pour flags QC
     * @return true si géométrie valide (ou réparée avec succès)
     */
    bool validateAndRepairGeometry(OGRGeometry* geom, AdministrativeZone_s& zone);

    /**
     * @brief Extrait les métadonnées OSM d'une Area
     * @param area Zone osmium
     * @param zone Structure à remplir
     * @return true si zone administrative valide
     */
    bool extractMetadata(const osmium::Area& area, AdministrativeZone_s& zone);

    osmium::geom::WKBFactory<> m_WKBFactory;  ///< Factory pour conversion WKB
    ZoneContainer m_Zones;
    Stats m_Stats;
};
```

#### 4.1.1 Implémentation convertAreaToOGR

```cpp
std::unique_ptr<OGRGeometry>
OsmniumAdministrativeZoneExtractor_c::convertAreaToOGR(const osmium::Area& area) {
    try {
        // Conversion osmium::Area → WKB via factory
        std::string wkb = m_WKBFactory.create_multipolygon(area);

        // Conversion WKB → OGRGeometry
        OGRGeometry* geom = nullptr;
        OGRErr err = OGRGeometryFactory::createFromWkb(
            wkb.data(),
            nullptr,  // SRS (à définir si nécessaire)
            &geom,
            static_cast<int>(wkb.size())
        );

        if (err != OGRERR_NONE || geom == nullptr) {
            return nullptr;
        }

        return std::unique_ptr<OGRGeometry>(geom);

    } catch (const osmium::geometry_error& e) {
        // Log: erreur de géométrie osmium
        return nullptr;
    }
}
```

#### 4.1.2 Implémentation area handler

```cpp
void OsmniumAdministrativeZoneExtractor_c::area(const osmium::Area& area) {
    m_Stats.total_areas_processed++;

    AdministrativeZone_s zone;

    // 1. Extraire métadonnées et vérifier si zone administrative
    if (!extractMetadata(area, zone)) {
        m_Stats.rejected_no_admin_level++;
        return;
    }

    // 2. Convertir géométrie via WKB
    zone.geometry = convertAreaToOGR(area);
    if (!zone.geometry) {
        m_Stats.rejected_invalid_geometry++;
        return;
    }

    // 3. Valider et réparer si nécessaire
    if (!validateAndRepairGeometry(zone.geometry.get(), zone)) {
        m_Stats.rejected_invalid_geometry++;
        return;
    }

    // 4. Calculer aire et vérifier seuil
    zone.area_m2 = zone.geometry->get_Area();
    if (zone.area_m2 < AdminZoneConfig::AREA_REJECT_M2) {
        m_Stats.rejected_area_too_small++;
        return;
    }

    // 5. Préparer géométrie pour tests spatiaux rapides
    zone.prepared.reset(OGRCreatePreparedGeometry(zone.geometry.get()));

    m_Stats.valid_zones_extracted++;
    m_Zones.push_back(std::move(zone));
}
```

#### 4.1.3 Implémentation extractMetadata

```cpp
bool OsmniumAdministrativeZoneExtractor_c::extractMetadata(
    const osmium::Area& area,
    AdministrativeZone_s& zone)
{
    const osmium::TagList& tags = area.tags();

    // Vérifier admin_level
    const char* admin_level_str = tags.get_value_by_key("admin_level");
    if (!admin_level_str) {
        return false;  // Pas une zone administrative
    }

    int admin_level = std::atoi(admin_level_str);
    if (admin_level < AdminZoneConfig::MIN_ADMIN_LEVEL ||
        admin_level > AdminZoneConfig::MAX_ADMIN_LEVEL) {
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
    zone.is_from_relation = area.from_way() ? false : true;
    zone.admin_level = admin_level;
    zone.name = name;

    // QC: vérifier boundary tag
    const char* boundary = tags.get_value_by_key("boundary");
    if (!boundary || std::strcmp(boundary, "administrative") != 0) {
        zone.boundary_tag_missing = true;
        m_Stats.missing_boundary_tag++;
    }

    return true;
}
```

### 4.2 AdministrativeZoneManager_c

Gestionnaire responsable de la construction de la hiérarchie et de l'association segments-zones.

```cpp
#include <map>
#include <vector>
#include <ogr_spatialref.h>

/**
 * @brief Gestionnaire de zones administratives
 *
 * Construit la hiérarchie parent/enfant et associe les segments
 * routables à leurs zones administratives.
 */
class AdministrativeZoneManager_c {
public:
    AdministrativeZoneManager_c();
    ~AdministrativeZoneManager_c() = default;

    /**
     * @brief Charge les zones extraites
     * @param zones Vecteur de zones (ownership transféré)
     */
    void loadZones(std::vector<AdministrativeZone_s>&& zones);

    /**
     * @brief Construit la hiérarchie parent/enfant
     *
     * Algorithme batch par level (10→9→...→2).
     * Utilise l'axiome: parent(B) = argmax{level(A) : A contient B ET level(A) < level(B)}
     */
    void buildHierarchy();

    /**
     * @brief Trouve la zone la plus fine contenant un segment
     * @param segment Segment routable
     * @return Pointeur vers la zone (nullptr si aucune)
     */
    const AdministrativeZone_s* findZoneForSegment(const Segment_i& segment) const;

    /**
     * @brief Récupère la hiérarchie complète d'une zone (max 5 niveaux)
     * @param zone Zone de départ (la plus fine)
     * @return Vecteur des zones du plus fin au plus grossier
     */
    std::vector<const AdministrativeZone_s*> getHierarchy(
        const AdministrativeZone_s* zone) const;

    /**
     * @brief Statistiques de construction
     */
    struct HierarchyStats {
        size_t total_zones = 0;
        size_t zones_with_parent = 0;
        size_t orphan_zones = 0;
        size_t root_zones = 0;  // level 2 sans parent = normal
        std::map<int, size_t> zones_per_level;
    };

    const HierarchyStats& getHierarchyStats() const { return m_HierarchyStats; }

private:
    /**
     * @brief Construit l'index spatial R-Tree
     */
    void buildSpatialIndex();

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
     * @brief Trouve le point milieu d'un segment
     */
    OGRPoint computeMidpoint(const Segment_i& segment) const;

    /**
     * @brief Mappe les admin_level OSM vers les niveaux système (1-5)
     *
     * Mapping bottom-up dynamique basé sur les levels présents
     * dans la hiérarchie du segment.
     */
    void computeSystemLevels();

    std::vector<AdministrativeZone_s> m_Zones;
    std::map<int64_t, size_t> m_OsmIdToIndex;  ///< Index OSM ID → position
    std::map<int, std::vector<size_t>> m_ZonesByLevel;  ///< Zones groupées par admin_level

    // Index spatial (implémentation R-Tree GDAL)
    // À définir selon l'API GDAL utilisée

    HierarchyStats m_HierarchyStats;
};
```

#### 4.2.1 Implémentation buildHierarchy

```cpp
void AdministrativeZoneManager_c::buildHierarchy() {
    // Construire index spatial
    buildSpatialIndex();

    // Traiter par level décroissant (fin → grossier)
    for (int level = AdminZoneConfig::MAX_ADMIN_LEVEL;
         level >= AdminZoneConfig::MIN_ADMIN_LEVEL;
         --level)
    {
        auto it = m_ZonesByLevel.find(level);
        if (it == m_ZonesByLevel.end()) continue;

        for (size_t idx : it->second) {
            AdministrativeZone_s& zone = m_Zones[idx];

            // Chercher parent parmi les zones de level inférieur
            const AdministrativeZone_s* bestParent = nullptr;
            int bestParentLevel = -1;

            // Query R-Tree pour candidates
            // ... (selon implémentation R-Tree)

            for (int parentLevel = level - 1;
                 parentLevel >= AdminZoneConfig::MIN_ADMIN_LEVEL;
                 --parentLevel)
            {
                auto parentIt = m_ZonesByLevel.find(parentLevel);
                if (parentIt == m_ZonesByLevel.end()) continue;

                for (size_t parentIdx : parentIt->second) {
                    const AdministrativeZone_s& candidate = m_Zones[parentIdx];

                    if (isContainedWithTolerance(candidate, zone)) {
                        // argmax: on veut le level le plus élevé
                        if (candidate.admin_level > bestParentLevel) {
                            bestParent = &candidate;
                            bestParentLevel = candidate.admin_level;
                        }
                    }
                }

                // Si trouvé à ce level, pas besoin de chercher plus haut
                if (bestParent) break;
            }

            // Assigner parent
            if (bestParent) {
                zone.parent_osm_id = bestParent->osm_id;
                m_HierarchyStats.zones_with_parent++;
            } else if (level > AdminZoneConfig::MIN_ADMIN_LEVEL) {
                zone.is_orphan = true;
                m_HierarchyStats.orphan_zones++;
            } else {
                m_HierarchyStats.root_zones++;
            }
        }
    }

    // Mapper les niveaux système
    computeSystemLevels();
}
```

#### 4.2.2 Implémentation isContainedWithTolerance

```cpp
bool AdministrativeZoneManager_c::isContainedWithTolerance(
    const AdministrativeZone_s& container,
    const AdministrativeZone_s& contained) const
{
    // Test rapide avec PreparedGeometry
    if (container.prepared &&
        OGRPreparedGeometryContains(container.prepared.get(),
                                     contained.geometry.get())) {
        return true;
    }

    // Fallback avec tolérance pour micro-dépassements
    // Calculer la partie de 'contained' qui dépasse 'container'
    std::unique_ptr<OGRGeometry> diff(
        contained.geometry->Difference(container.geometry.get()));

    if (!diff || diff->IsEmpty()) {
        return true;  // Entièrement contenu
    }

    double overflowArea = diff->get_Area();
    double ratio = overflowArea / contained.area_m2;

    return ratio < AdminZoneConfig::CONTAINMENT_TOLERANCE;
}
```

#### 4.2.3 Implémentation findZoneForSegment

```cpp
const AdministrativeZone_s* AdministrativeZoneManager_c::findZoneForSegment(
    const Segment_i& segment) const
{
    // 1. Calculer point milieu
    OGRPoint midpoint = computeMidpoint(segment);

    // 2. Query R-Tree avec le point
    std::vector<const AdministrativeZone_s*> candidates;
    // ... (query R-Tree)

    // 3. Filtrer les zones qui contiennent le point
    const AdministrativeZone_s* bestZone = nullptr;
    int bestLevel = -1;

    for (const auto* zone : candidates) {
        bool contains = false;

        if (zone->prepared) {
            contains = OGRPreparedGeometryContains(
                zone->prepared.get(), &midpoint);
        } else {
            contains = zone->geometry->Contains(&midpoint);
        }

        if (contains && zone->admin_level > bestLevel) {
            bestZone = zone;
            bestLevel = zone->admin_level;
        }
    }

    // 4. Fallback si aucune zone trouvée
    if (!bestZone) {
        // Buffer autour du midpoint
        std::unique_ptr<OGRGeometry> buffer(
            midpoint.Buffer(AdminZoneConfig::BUFFER_FALLBACK_M));

        for (const auto* zone : candidates) {
            if (zone->geometry->Intersects(buffer.get()) &&
                zone->admin_level > bestLevel) {
                bestZone = zone;
                bestLevel = zone->admin_level;
            }
        }
    }

    return bestZone;
}
```

---

## 5. Flux d'exécution

### 5.1 Séquence d'initialisation

```
1. OsmnNetworkReader lit le fichier OSM PBF
   │
   ├─→ Pass 1: Collecter relations et ways pour area::Assembler
   │
   ├─→ Pass 2: osmium::area::Assembler construit les Areas
   │           ↓
   │    OsmniumAdministrativeZoneExtractor_c::area() appelé pour chaque Area
   │           ↓
   │    Conversion Area → WKB → OGRGeometry
   │           ↓
   │    Validation + métadonnées
   │
   └─→ Pass 3 (existant): Construction réseau routable
```

### 5.2 Séquence de requête

```
Segment_i segment = getSegment();
    │
    ▼
AdministrativeZoneManager_c::findZoneForSegment(segment)
    │
    ├─→ Calcul point milieu
    │
    ├─→ Query R-Tree
    │
    ├─→ Test containment (PreparedGeometry)
    │
    └─→ Retour zone la plus fine (admin_level max)
           │
           ▼
AdministrativeZoneManager_c::getHierarchy(zone)
    │
    └─→ Remontée parent_osm_id jusqu'à racine (max 5)
```

---

## 6. Intégration avec le code existant

### 6.1 Modifications OsmnNetworkReader

```cpp
class OsmnNetworkReader {
public:
    // ... méthodes existantes ...

    /**
     * @brief Récupère le gestionnaire de zones administratives
     * @return Référence au manager (disponible après lecture)
     */
    const AdministrativeZoneManager_c& getAdminZoneManager() const;

private:
    // ... membres existants ...

    std::unique_ptr<AdministrativeZoneManager_c> m_AdminZoneManager;
};
```

### 6.2 Extension Segment_i (optionnel)

```cpp
class Segment_i {
public:
    // ... méthodes existantes ...

    /**
     * @brief Récupère l'ID OSM de la zone administrative
     * @return OSM ID de la zone la plus fine (0 si non assigné)
     */
    virtual int64_t getAdminZoneId() const = 0;
};
```

---

## 7. Considérations de performance

### 7.1 Complexité algorithmique

| Opération | Complexité | Notes |
|-----------|------------|-------|
| Extraction zones | O(N) | N = nombre d'areas OSM |
| Construction hiérarchie | O(N log N) | Grâce au R-Tree |
| Association segment | O(log N) | Query R-Tree + tests |

### 7.2 Utilisation mémoire

- **OGRGeometry**: ~1-10 KB par zone selon complexité
- **PreparedGeometry**: ~2x taille géométrie (cache interne)
- **R-Tree**: ~50 bytes par entrée

Pour la France (~40,000 zones admin): ~500 MB estimé

### 7.3 Optimisations possibles

1. **Lazy PreparedGeometry**: Créer uniquement pour zones fréquemment testées
2. **Cache LRU**: Pour résultats findZoneForSegment
3. **Parallélisation**: Construction hiérarchie par level indépendant

---

## 8. Qualité et logging

### 8.1 Niveaux de log

```cpp
enum class QCLevel { INFO, WARNING, ERROR };

// Exemples de logs QC
LOG(QCLevel::WARNING, "Zone {} missing boundary tag", osm_id);
LOG(QCLevel::WARNING, "Zone {} area {} m² < warning threshold", osm_id, area);
LOG(QCLevel::WARNING, "Zone {} is orphan (level {} without parent)", osm_id, level);
LOG(QCLevel::INFO, "Zone {} geometry repaired with MakeValid()", osm_id);
```

### 8.2 Rapport de statistiques

```cpp
void printExtractionReport(const OsmniumAdministrativeZoneExtractor_c::Stats& stats) {
    // Total processed, valid, rejected (par raison), repaired, etc.
}

void printHierarchyReport(const AdministrativeZoneManager_c::HierarchyStats& stats) {
    // Zones par level, avec/sans parent, orphelins, racines
}
```

---

## 9. Tests recommandés

### 9.1 Tests unitaires

1. **Conversion WKB**: Area simple → OGRPolygon
2. **Conversion WKB**: Area avec inner rings → OGRPolygon avec trous
3. **Containment strict**: Zone B entièrement dans A
4. **Containment tolérance**: Zone B dépasse de 0.5% → accepté
5. **Containment rejet**: Zone B dépasse de 2% → rejeté
6. **Hiérarchie**: Chain level 2 → 4 → 6 → 8

### 9.2 Tests d'intégration

1. **Extraction région test**: Extraire zones d'un petit fichier OSM
2. **Hiérarchie France**: Vérifier chaîne Pays → Région → Département → Commune
3. **Association segments**: Vérifier segment dans Paris → zone Paris

### 9.3 Données de test

- `tests/data/luxembourg-latest.osm.pbf` (petit pays, hiérarchie complète)
- `tests/data/ile-de-france.osm.pbf` (région avec beaucoup de communes)

---

## 10. Prochaines étapes

1. [ ] Implémenter `OsmniumAdministrativeZoneExtractor_c`
2. [ ] Implémenter `AdministrativeZoneManager_c`
3. [ ] Intégrer dans `OsmnNetworkReader`
4. [ ] Écrire tests unitaires
5. [ ] Benchmark sur données réelles
6. [ ] Documentation API

---

*Document généré dans le cadre de l'analyse organique - Pipeline Import Zones Administratives OSM*
