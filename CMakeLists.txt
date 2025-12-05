cmake_minimum_required(VERSION 3.16)
project(osm_admin_zones VERSION 1.0.0 LANGUAGES CXX)

# C++20
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Options
option(BUILD_TESTS "Build unit tests" ON)

# Trouver les dépendances
find_package(GDAL REQUIRED)

# libosmium (header-only, mais nécessite certaines libs)
find_package(Osmium REQUIRED COMPONENTS io)

# Threads pour osmium
find_package(Threads REQUIRED)

# Sources
set(SOURCES
    src/OsmniumAdministrativeZoneExtractor_c.cpp
    src/AdministrativeZoneManager_c.cpp
    src/OsmnNetworkReader_c.cpp
)

set(HEADERS
    include/AdministrativeZone_s.h
    include/OsmniumAdministrativeZoneExtractor_c.h
    include/AdministrativeZoneManager_c.h
    include/OsmnNetworkReader_c.h
)

# Bibliothèque principale
add_library(osm_admin_zones ${SOURCES} ${HEADERS})

target_include_directories(osm_admin_zones
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${OSMIUM_INCLUDE_DIRS}
)

target_link_libraries(osm_admin_zones
    PUBLIC
        GDAL::GDAL
    PRIVATE
        ${OSMIUM_LIBRARIES}
        Threads::Threads
)

# Définitions pour Windows
if(WIN32)
    target_compile_definitions(osm_admin_zones PRIVATE
        _USE_MATH_DEFINES
        NOMINMAX
    )
endif()

# Warnings
if(MSVC)
    target_compile_options(osm_admin_zones PRIVATE /W4)
else()
    target_compile_options(osm_admin_zones PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Exemple d'utilisation
add_executable(admin_zones_example examples/main.cpp)
target_link_libraries(admin_zones_example PRIVATE osm_admin_zones)

# Tests
if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Installation
install(TARGETS osm_admin_zones
    EXPORT osm_admin_zones-targets
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
    RUNTIME DESTINATION bin
)

install(FILES ${HEADERS} DESTINATION include/osm)

install(EXPORT osm_admin_zones-targets
    FILE osm_admin_zones-targets.cmake
    NAMESPACE osm::
    DESTINATION lib/cmake/osm_admin_zones
)
