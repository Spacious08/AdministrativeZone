# Tests unitaires

# Trouver Google Test (ou utiliser FetchContent)
find_package(GTest QUIET)

if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.14.0
    )
    # Pour Windows: empêcher l'override des options du compilateur
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

# Tests unitaires
add_executable(osm_admin_zones_tests
    test_administrative_zone.cpp
    test_zone_extractor.cpp
    test_zone_manager.cpp
)

# Tests d'intégration (nécessitent fichiers OSM)
add_executable(osm_admin_zones_integration_tests
    test_integration.cpp
)

target_link_libraries(osm_admin_zones_integration_tests
    PRIVATE
        osm_admin_zones
        GTest::gtest
        GTest::gtest_main
)

# Copier les données de test
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/data DESTINATION ${CMAKE_CURRENT_BINARY_DIR})

target_link_libraries(osm_admin_zones_tests
    PRIVATE
        osm_admin_zones
        GTest::gtest
        GTest::gtest_main
)

# Découverte automatique des tests
include(GoogleTest)
gtest_discover_tests(osm_admin_zones_tests)
gtest_discover_tests(osm_admin_zones_integration_tests)
