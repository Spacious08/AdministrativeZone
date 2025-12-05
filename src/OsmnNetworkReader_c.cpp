#include "OsmnNetworkReader_c.h"

#include <iostream>

#include <osmium/io/any_input.hpp>
#include <osmium/io/reader.hpp>
#include <osmium/area/assembler.hpp>
#include <osmium/area/multipolygon_manager.hpp>
#include <osmium/handler/node_locations_for_ways.hpp>
#include <osmium/index/map/flex_mem.hpp>
#include <osmium/visitor.hpp>

namespace osm {

namespace QCLevel {
    constexpr int INFO = 0;
    constexpr int WARNING = 1;
    constexpr int ERROR = 2;
}

OsmnNetworkReader_c::OsmnNetworkReader_c()
    : m_AdminZoneManager{std::make_unique<AdministrativeZoneManager_c>()}
    , m_ReadStats{}
    , m_ExtractAdminZones{true}
    , m_QCLogCallback{nullptr}
{
}

OsmnNetworkReader_c::~OsmnNetworkReader_c() = default;

void OsmnNetworkReader_c::setQCLogCallback(QCLogCallback callback) {
    m_QCLogCallback = callback;
    if (m_AdminZoneManager) {
        m_AdminZoneManager->setQCLogCallback(callback);
    }
}

bool OsmnNetworkReader_c::read(const std::string& filename) {
    logQC(QCLevel::INFO, "Début lecture: " + filename);

    // 1. Extraire les zones administratives (si activé)
    if (m_ExtractAdminZones) {
        if (!extractAdminZones(filename)) {
            logQC(QCLevel::WARNING, "Extraction zones administratives échouée ou partielle");
            // Continue quand même avec le réseau
        }
    }

    // 2. Extraire le réseau routable
    if (!extractNetwork(filename)) {
        logQC(QCLevel::ERROR, "Extraction réseau échouée");
        return false;
    }

    logQC(QCLevel::INFO, "Lecture terminée: " +
          std::to_string(m_AdminZoneManager->getZoneCount()) + " zones, " +
          std::to_string(m_ReadStats.segments_created) + " segments");

    return true;
}

bool OsmnNetworkReader_c::extractAdminZones(const std::string& filename) {
    logQC(QCLevel::INFO, "Extraction zones administratives...");

    try {
        // Configuration de l'assembleur de multipolygones
        osmium::area::Assembler::config_type assembler_config;
        assembler_config.create_empty_areas = false;

        // Manager pour les relations multipolygon/boundary
        osmium::area::MultipolygonManager<osmium::area::Assembler> mp_manager{assembler_config};

        // === Pass 1: Collecter les relations ===
        logQC(QCLevel::INFO, "Pass 1: Collecte des relations...");
        {
            osmium::io::Reader reader1{filename, osmium::osm_entity_bits::relation};
            osmium::relations::read_relations(reader1, mp_manager);
            reader1.close();
        }
        logQC(QCLevel::INFO, "Relations collectées: " +
              std::to_string(mp_manager.used_memory() / 1024 / 1024) + " MB utilisés");

        // === Pass 2: Assembler les areas ===
        logQC(QCLevel::INFO, "Pass 2: Assemblage des areas...");

        // Index pour les locations des nodes
        using index_type = osmium::index::map::FlexMem<osmium::unsigned_object_id_type, osmium::Location>;
        using location_handler_type = osmium::handler::NodeLocationsForWays<index_type>;

        index_type index;
        location_handler_type location_handler{index};

        // Extracteur de zones
        OsmniumAdministrativeZoneExtractor_c extractor;
        extractor.setQCLogCallback(m_QCLogCallback);

        {
            osmium::io::Reader reader2{filename};

            // Handler qui appelle l'extracteur pour chaque area assemblée
            osmium::apply(
                reader2,
                location_handler,
                mp_manager.handler([&extractor](const osmium::Area& area) {
                    extractor.area(area);
                })
            );

            reader2.close();
        }

        // Récupérer les statistiques d'extraction
        m_ReadStats.extraction_stats = extractor.getStats();

        logQC(QCLevel::INFO, "Extraction: " +
              std::to_string(m_ReadStats.extraction_stats.valid_zones_extracted) + " zones valides, " +
              std::to_string(m_ReadStats.extraction_stats.rejected_no_name) + " sans nom, " +
              std::to_string(m_ReadStats.extraction_stats.rejected_no_admin_level) + " sans admin_level");

        // === Pass 3 (implicite): Charger et construire hiérarchie ===
        logQC(QCLevel::INFO, "Construction hiérarchie...");

        m_AdminZoneManager->loadZones(extractor.extractZones());
        m_AdminZoneManager->buildHierarchy();

        m_ReadStats.hierarchy_stats = m_AdminZoneManager->getHierarchyStats();

        logQC(QCLevel::INFO, "Hiérarchie: " +
              std::to_string(m_ReadStats.hierarchy_stats.zones_with_parent) + " avec parent, " +
              std::to_string(m_ReadStats.hierarchy_stats.root_zones) + " racines, " +
              std::to_string(m_ReadStats.hierarchy_stats.orphan_zones) + " orphelins");

        return true;

    } catch (const osmium::io_error& e) {
        logQC(QCLevel::ERROR, "Erreur IO osmium: " + std::string(e.what()));
        return false;
    } catch (const std::exception& e) {
        logQC(QCLevel::ERROR, "Erreur extraction: " + std::string(e.what()));
        return false;
    }
}

bool OsmnNetworkReader_c::extractNetwork(const std::string& filename) {
    logQC(QCLevel::INFO, "Extraction réseau routable...");

    // ============================================================
    // TODO: Intégrer votre implémentation existante ici
    //
    // Cette méthode devrait:
    // 1. Lire les ways avec highway=*
    // 2. Construire les segments routables
    // 3. Optionnellement associer chaque segment à sa zone admin:
    //
    //    for (auto& segment : segments) {
    //        const auto* zone = m_AdminZoneManager->findZoneForSegment(segment);
    //        if (zone) {
    //            segment.setAdminZoneId(zone->osm_id);
    //        }
    //    }
    //
    // ============================================================

    try {
        // Index pour les locations
        using index_type = osmium::index::map::FlexMem<osmium::unsigned_object_id_type, osmium::Location>;
        using location_handler_type = osmium::handler::NodeLocationsForWays<index_type>;

        index_type index;
        location_handler_type location_handler{index};

        osmium::io::Reader reader{filename,
            osmium::osm_entity_bits::node | osmium::osm_entity_bits::way};

        // Votre handler de réseau existant irait ici
        // NetworkHandler network_handler;

        osmium::apply(reader, location_handler /*, network_handler */);

        reader.close();

        // m_ReadStats.nodes_processed = network_handler.getNodeCount();
        // m_ReadStats.ways_processed = network_handler.getWayCount();
        // m_ReadStats.segments_created = network_handler.getSegmentCount();

        logQC(QCLevel::INFO, "Réseau extrait (implémentation stub)");
        return true;

    } catch (const std::exception& e) {
        logQC(QCLevel::ERROR, "Erreur extraction réseau: " + std::string(e.what()));
        return false;
    }
}

void OsmnNetworkReader_c::logQC(int level, const std::string& message) {
    if (m_QCLogCallback) {
        m_QCLogCallback(level, message);
    }
}

} // namespace osm
