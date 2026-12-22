add_executable(hind_tests
    main.cpp
    test_core.cpp
    test_scene.cpp
    test_project.cpp
    test_assets.cpp
    test_session.cpp
    test_editor.cpp
    test_editor_api.cpp
    test_probes.cpp
    test_zip.cpp
    test_meshio.cpp
    test_import_manager.cpp
    test_import_api.cpp
    test_unitypackage.cpp
    test_unityyaml.cpp
    test_unityconvert.cpp
    test_csharp.cpp
    test_render_math.cpp
    test_pbr_ref.cpp
    test_render_scene.cpp
    test_image.cpp
    test_prefab.cpp
    test_scene_manager.cpp
    test_physics.cpp
    test_animation.cpp
    test_script.cpp
    test_visual.cpp
    test_cs2lua.cpp
    test_gameplay.cpp
    test_play.cpp
    test_ship.cpp)
target_link_libraries(hind_tests PRIVATE hind_engine)
add_test(NAME hind_tests COMMAND hind_tests)

# ---- اختبارات العارض الحقيقية على GLES3 (تُبنى فقط إن وُجدت مكتبات GLES/EGL) ----
if(TARGET hind_render)
    find_library(HIND_EGL_LIB EGL)
    if(HIND_EGL_LIB)
        add_executable(hind_gl_tests main.cpp gl/test_gl_renderer.cpp gl/test_gl_pipeline.cpp)
        target_link_libraries(hind_gl_tests PRIVATE hind_render ${HIND_EGL_LIB})
        add_test(NAME hind_gl_tests COMMAND hind_gl_tests)
    endif()
endif()
