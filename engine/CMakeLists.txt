cmake_minimum_required(VERSION 3.18)

find_package(ZLIB REQUIRED)

file(GLOB HIND_LUA_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lua/*.c)
add_library(hind_lua STATIC ${HIND_LUA_SOURCES})
target_include_directories(hind_lua PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lua)
set_target_properties(hind_lua PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)

add_library(hind_engine STATIC
    src/Log.cpp
    src/Ids.cpp
    src/Json.cpp
    src/FileSystem.cpp
    src/Component.cpp
    src/Scene.cpp
    src/Prefab.cpp
    src/SceneManager.cpp
    src/Physics.cpp
    src/Animation.cpp
    src/Script.cpp
    src/PlaySession.cpp
    src/Ship.cpp
    src/Audio.cpp
    src/Particles.cpp
    src/UiLayout.cpp
    src/Terrain.cpp
    src/Navigation.cpp
    src/VisualScript.cpp
    src/AssetDatabase.cpp
    src/Project.cpp
    src/EngineSession.cpp
    src/editor/Command.cpp
    src/editor/EditorCamera.cpp
    src/editor/Gizmo.cpp
    src/editor/Editor.cpp
    src/editor/SceneViewRender.cpp
    src/editor/Layout.cpp
    src/editor/EditorApi.cpp
    src/import/Zip.cpp
    src/import/MeshIO.cpp
    src/import/Probes.cpp
    src/import/ImportManager.cpp
    src/import/UnityPackage.cpp
    src/import/UnityYaml.cpp
    src/import/UnityConvert.cpp
    src/import/CSharpToLua.cpp
    src/render/Builtin.cpp
    src/render/Material.cpp
    src/render/RenderScene.cpp
    src/render/ImageDecode.cpp)

target_include_directories(hind_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(hind_engine PUBLIC ZLIB::ZLIB hind_lua)
target_compile_features(hind_engine PUBLIC cxx_std_17)
set_target_properties(hind_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    target_compile_options(hind_engine PRIVATE -Wall -Wextra)
endif()

# ---- العارض (OpenGL ES 3): يُبنى فقط إن وُجدت مكتبات GLES. على Android تأتي من NDK ----
if(ANDROID)
    # مكتبات GLES من NDK (الترويسات ضمن sysroot)
    set(HIND_GLES_LIB GLESv3)
    set(HIND_HAVE_GLES TRUE)
else()
    find_library(HIND_GLES_LIB NAMES GLESv3 GLESv2)
    find_path(HIND_GLES3_INC GLES3/gl3.h)
    if(HIND_GLES_LIB AND HIND_GLES3_INC)
        set(HIND_HAVE_GLES TRUE)
    endif()
endif()
if(HIND_HAVE_GLES)
    add_library(hind_render STATIC src/render/GlRenderer.cpp src/render/SceneRenderer.cpp)
    if(HIND_GLES3_INC)
        target_include_directories(hind_render PUBLIC ${HIND_GLES3_INC})
    endif()
    target_link_libraries(hind_render PUBLIC hind_engine ${HIND_GLES_LIB})
    set_target_properties(hind_render PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(NOT MSVC)
        target_compile_options(hind_render PRIVATE -Wall -Wextra)
    endif()
else()
    message(STATUS "GLES3 not found: hind_render and GL tests are skipped")
endif()
