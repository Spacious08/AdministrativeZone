#ifndef OSMN_NETWORK_READER_C_H
#define OSMN_NETWORK_READER_C_H

#include "AdministrativeZoneManager_c.h"
#include "OsmniumAdministrativeZoneExtractor_c.h"

#include <string>
#include <memory>
#include <vector>
#include <functional>

#include <osmium/io/reader.hpp>
#include <osmium/area/assembler.hpp>
#include <osmium/area/multipolygon_manager.hpp>

namespace osm {

/**
 * @brief Lecteur de réseau OSM avec support zones administratives
 *
 * Cette classe intègre:
 * - Lecture des fichiers OSM (PBF/XML)
 * - Extraction des zones administratives via area::Assembler
 * - Construction de la hiérarchie des zones
 * - Association segments ↔ zones
 *
 * Usage:
 * @code
 * OsmnNetworkReader_c reader;
 * reader.setQCLogCallback([](int level, const std::string& msg) {
 *     std::cerr << msg << std::endl;
 * });
 *
 * reader.read("france.osm.pbf");
 *
 * // Accéder aux zones
 * const auto& manager = reader.getAdminZoneManager();
 * const auto* zone = manager.findZoneForPoint(2.3522, 48.8566); // Paris
 * @endcode
 */
class OsmnNetworkReader_c {
public:
    /**
     * @brief Callback pour logging QC
     */
    using QCLogCallback = std::function<void(int level, const std::string& message)>;

    /**
     * @brief Statistiques de lecture
     */
    struct ReadStats {
        // Zones administratives
        OsmniumAdministrativeZoneExtractor_c::Stats extraction_stats;
        AdministrativeZoneManager_c::HierarchyStats hierarchy_stats;

        // Réseau (à compléter selon votre implémentation existante)
        size_t nodes_processed = 0;
        size_t ways_processed = 0;
        size_t segments_created = 0;
    };

    /**
     * @brief Constructeur
     */
    OsmnNetworkReader_c();

    /**
     * @brief Destructeur
     */
    ~OsmnNetworkReader_c();

    // Non copiable
    OsmnNetworkReader_c(const OsmnNetworkReader_c&) = delete;
    OsmnNetworkReader_c& operator=(const OsmnNetworkReader_c&) = delete;

    /**
     * @brief Lit un fichier OSM et extrait réseau + zones administratives
     * @param filename Chemin vers le fichier OSM (PBF ou XML)
     * @return true si lecture réussie
     */
    bool read(const std::string& filename);

    /**
     * @brief Récupère le gestionnaire de zones administratives
     * @return Référence constante au manager
     * @pre read() doit avoir été appelé avec succès
     */
    const AdministrativeZoneManager_c& getAdminZoneManager() const {
        return *m_AdminZoneManager;
    }

    /**
     * @brief Récupère le gestionnaire de zones (non-const pour modifications)
     */
    AdministrativeZoneManager_c& getAdminZoneManager() {
        return *m_AdminZoneManager;
    }

    /**
     * @brief Vérifie si les zones ont été chargées
     */
    bool hasAdminZones() const {
        return m_AdminZoneManager && m_AdminZoneManager->getZoneCount() > 0;
    }

    /**
     * @brief Récupère les statistiques de lecture
     */
    const ReadStats& getReadStats() const { return m_ReadStats; }

    /**
     * @brief Définit le callback de logging QC
     */
    void setQCLogCallback(QCLogCallback callback);

    /**
     * @brief Active/désactive l'extraction des zones administratives
     * @param enable true pour activer (défaut), false pour désactiver
     */
    void setAdminZoneExtractionEnabled(bool enable) {
        m_ExtractAdminZones = enable;
    }

    /**
     * @brief Vérifie si l'extraction des zones est activée
     */
    bool isAdminZoneExtractionEnabled() const {
        return m_ExtractAdminZones;
    }

private:
    /**
     * @brief Extrait les zones administratives du fichier OSM
     * @param filename Chemin vers le fichier
     * @return true si extraction réussie
     */
    bool extractAdminZones(const std::string& filename);

    /**
     * @brief Extrait le réseau routable (votre implémentation existante)
     * @param filename Chemin vers le fichier
     * @return true si extraction réussie
     */
    bool extractNetwork(const std::string& filename);

    /**
     * @brief Log un message QC
     */
    void logQC(int level, const std::string& message);

    // Gestionnaire de zones
    std::unique_ptr<AdministrativeZoneManager_c> m_AdminZoneManager;

    // Statistiques
    ReadStats m_ReadStats;

    // Configuration
    bool m_ExtractAdminZones = true;

    // Callback logging
    QCLogCallback m_QCLogCallback;
};

} // namespace osm

#endif // OSMN_NETWORK_READER_C_H
