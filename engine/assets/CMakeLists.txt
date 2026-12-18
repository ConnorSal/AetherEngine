# Aether::Assets - the asset pipeline: GUIDs and .meta files, the importers (glTF, FBX, textures, fonts, audio),
# the content-addressed import cache and the asset database with its file watcher. Platform-independent
# except for block compression, which uses DirectXTex (Windows; elsewhere textures stay uncompressed).
find_package(Stb REQUIRED)
find_path(CGLTF_INCLUDE_DIR cgltf.h REQUIRED)
find_path(MINIAUDIO_INCLUDE_DIR miniaudio.h REQUIRED)
find_path(XXHASH_INCLUDE_DIR xxhash.h REQUIRED)
include(AetherUfbx)

# The single-file libraries, compiled once and without the engine's warning flags.
add_library(AetherAssetsThirdParty STATIC src/ThirdParty.cpp src/MiniaudioDecoder.h)
target_include_directories(AetherAssetsThirdParty SYSTEM PRIVATE
    "${Stb_INCLUDE_DIR}" "${CGLTF_INCLUDE_DIR}" "${MINIAUDIO_INCLUDE_DIR}")
target_link_libraries(AetherAssetsThirdParty PUBLIC Aether::Core)
target_compile_features(AetherAssetsThirdParty PUBLIC cxx_std_20)
set_target_properties(AetherAssetsThirdParty PROPERTIES FOLDER "ThirdParty")
if(MSVC)
    target_compile_options(AetherAssetsThirdParty PRIVATE /W0 /utf-8)
    target_compile_definitions(AetherAssetsThirdParty PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(AetherAssetsThirdParty PRIVATE -w)
endif()

aether_add_module(Assets
    SOURCES
        include/aether/assets/AssetData.h
        include/aether/assets/AssetDatabase.h
        include/aether/assets/Hash.h
        include/aether/assets/Importer.h
        include/aether/assets/ImportSettings.h
        src/AssetData.cpp
        src/AssetDatabase.cpp
        src/Binary.h
        src/Hash.cpp
        src/Importer.cpp
        src/ImportSettings.cpp
        src/importers/AudioImporter.cpp
        src/importers/BlockCompress.cpp
        src/importers/Common.cpp
        src/importers/FbxImporter.cpp
        src/importers/FontImporter.cpp
        src/importers/GltfImporter.cpp
        src/importers/Importers.h
        src/importers/TextureImporter.cpp
    PUBLIC_DEPS
        Aether::Core
        Aether::Platform
        Aether::Reflection
        Aether::Jobs
    PRIVATE_DEPS
        AetherAssetsThirdParty
        AetherUfbx)
target_include_directories(AetherAssets SYSTEM PRIVATE
    "${Stb_INCLUDE_DIR}" "${CGLTF_INCLUDE_DIR}" "${XXHASH_INCLUDE_DIR}")

if(WIN32)
    find_package(directxtex CONFIG REQUIRED)
    target_link_libraries(AetherAssets PRIVATE Microsoft::DirectXTex)
    target_compile_definitions(AetherAssets PRIVATE AETHER_HAS_DIRECTXTEX=1)
else()
    find_package(directxtex CONFIG QUIET)
    if(directxtex_FOUND)
        target_link_libraries(AetherAssets PRIVATE Microsoft::DirectXTex)
        target_compile_definitions(AetherAssets PRIVATE AETHER_HAS_DIRECTXTEX=1)
    else()
        message(STATUS "DirectXTex not found: textures are imported uncompressed in this build")
    endif()
endif()
