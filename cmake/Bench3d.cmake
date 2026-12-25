# Pure C++20 3D workbench core library (zero SDL3/OpenGL/ImGui/SystemC dependencies).
add_library(vzlab_bench_3d_core STATIC
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/board_model.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/control_client.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/deck_layout.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/hud_layout.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/label_layout.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/meshgen.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/pmod_cards.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/png_writer.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/scene.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/silkscreen.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/studio_misc.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/top_bar_plan.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/workbench_layout.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/workspace3d.cpp")
vzlab_library(vzlab_bench_3d_core)
target_link_libraries(vzlab_bench_3d_core PUBLIC vzlab_ipc vzlab_common)

if(BUILD_TESTING)
  add_executable(vzlab-bench3d-tests
    "${CMAKE_CURRENT_LIST_DIR}/../tests/bench3d/test_bench3d_headless.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/cli.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/artifacts.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/rtl_bindings.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/project_launcher.cpp")
  vzlab_library(vzlab-bench3d-tests)
  target_include_directories(vzlab-bench3d-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d")
  target_link_libraries(vzlab-bench3d-tests PRIVATE vzlab_bench_3d_core vzlab_ipc vzlab_trace vzlab_sim vzlab_pmod_card_runtime vzlab_plugin_api vzlab_common ${CMAKE_DL_LIBS})
  add_dependencies(vzlab-bench3d-tests vzlabctl vzlab-plsim)
  if(TARGET vzlab_pmod_oled AND TARGET vzlab_pmod_acl)
    add_dependencies(vzlab-bench3d-tests vzlab_pmod_oled vzlab_pmod_acl)
  endif()
  if(TARGET vzlab_pmod_ssd)
    add_dependencies(vzlab-bench3d-tests vzlab_pmod_ssd)
  endif()
  foreach(case
      board-model
      meshgen-golden
      silkscreen-golden
      scene-picking
      workbench-layout
      deck-layout
      analyzer-lanes
      top-bar-plan
      keymap-uniqueness
      board-framing
      theme-contrast
      scope-truth
      display-metrics
      studio-settings
      project-launcher
      board-visual-ipc
      probe-mask-sync
      vga-caps-gating
      vga-attach-timeout
      vga-attach-rejected
      camera-zoom
      top-lighting
      board-power
      overlay-zorder)
    add_test(NAME bench3d.${case} COMMAND vzlab-bench3d-tests --case ${case})
    set_tests_properties(bench3d.${case} PROPERTIES TIMEOUT 15)
  endforeach()
  foreach(case
      png-writer
      onboarding-state
      ar-label-layout
      rtl-bindings
      highlight-bus
      slow-motion
      input-markers
      workspace3d
      pmod-cards-geometry
      cli)
    add_test(NAME bench3d.${case} COMMAND vzlab-bench3d-tests --case ${case})
    set_tests_properties(bench3d.${case} PROPERTIES TIMEOUT 10)
  endforeach()
  add_test(NAME bench3d.ipc-v12-live-worker
    COMMAND vzlab-bench3d-tests --case ipc-v12-live-worker
      --vzlabctl $<TARGET_FILE:vzlabctl>
      --worker $<TARGET_FILE:vzlab-plsim>)
  set_tests_properties(bench3d.ipc-v12-live-worker PROPERTIES TIMEOUT 20)
  add_test(NAME bench3d.pmod-mux-live-worker
    COMMAND vzlab-bench3d-tests --case pmod-mux-live-worker
      --vzlabctl $<TARGET_FILE:vzlabctl>
      --worker $<TARGET_FILE:vzlab-plsim>)
  set_tests_properties(bench3d.pmod-mux-live-worker PROPERTIES TIMEOUT 45)
  if(TARGET vzlab_pmod_oled AND TARGET vzlab_pmod_acl)
    add_test(NAME bench3d.pmod-card-runtime
      COMMAND vzlab-bench3d-tests --case pmod-card-runtime)
    set_tests_properties(bench3d.pmod-card-runtime PROPERTIES
      TIMEOUT 15
      ENVIRONMENT "VZLAB_PMOD_PLUGIN_DIR=$<TARGET_FILE_DIR:vzlab_pmod_acl>")

    add_test(NAME bench3d.pmod-cards-live-worker
      COMMAND vzlab-bench3d-tests --case pmod-cards-live-worker
        --vzlabctl $<TARGET_FILE:vzlabctl>
        --worker $<TARGET_FILE:vzlab-plsim>)
    set_tests_properties(bench3d.pmod-cards-live-worker PROPERTIES
      TIMEOUT 45
      ENVIRONMENT "VZLAB_PMOD_PLUGIN_DIR=$<TARGET_FILE_DIR:vzlab_pmod_acl>")
  endif()
endif()

if(VZLAB_BENCH)
  add_library(vzlab_bench_3d_gl STATIC
    "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/gl_renderer.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/vga_texture.cpp")
  vzlab_library(vzlab_bench_3d_gl)
  target_link_libraries(vzlab_bench_3d_gl PUBLIC vzlab_bench_3d_core SDL3::SDL3 OpenGL::GL vzlab_common)

  add_executable(vzlab-bench-3d
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/main.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/cli.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/net_meta.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/fonts.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/artifacts.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/rtl_bindings.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/project_launcher.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/app_core.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/app_session.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/app_demo.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/ui_widgets.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/ui_viewport.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/ui_analyzer.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/ui_inspector.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/ui_deck.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/ui_project.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/ui_vga.cpp")
  vzlab_library(vzlab-bench-3d)
  target_include_directories(vzlab-bench-3d PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d")
  target_link_libraries(vzlab-bench-3d PRIVATE
    vzlab_bench_3d_core
    vzlab_ipc
    vzlab_imgui
    vzlab_trace
    vzlab_plugin_api
    vzlab_bench_3d_gl
    vzlab_common)

  # Bundled OFL UI fonts (Inter + Adwaita Mono). fonts.cpp probes
  # <exe_dir>/assets/fonts first, then the source tree, then system paths.
  set(vzlab_bench3d_font_dir "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts")
  target_compile_definitions(vzlab-bench-3d PRIVATE
    VZLAB_BENCH3D_SOURCE_FONTS_DIR="${vzlab_bench3d_font_dir}")
  file(GLOB vzlab_bench3d_font_files CONFIGURE_DEPENDS
    "${vzlab_bench3d_font_dir}/*.ttf" "${vzlab_bench3d_font_dir}/LICENSE-*.txt")
  if(vzlab_bench3d_font_files)
    add_custom_command(TARGET vzlab-bench-3d POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:vzlab-bench-3d>/assets/fonts"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${vzlab_bench3d_font_files}
        "$<TARGET_FILE_DIR:vzlab-bench-3d>/assets/fonts/"
      VERBATIM)
  endif()

  find_package(Freetype QUIET)
  set(vzlab_bench3d_imgui_dir "${imgui}")
  if(NOT vzlab_bench3d_imgui_dir AND EXISTS "${CMAKE_SOURCE_DIR}/desktop-dependencies.lock.json")
    file(READ "${CMAKE_SOURCE_DIR}/desktop-dependencies.lock.json" vzlab_bench3d_desktop_lock)
    string(JSON vzlab_bench3d_imgui_commit GET "${vzlab_bench3d_desktop_lock}" imgui commit)
    set(vzlab_bench3d_imgui_dir "${CMAKE_SOURCE_DIR}/.deps/src/imgui-${vzlab_bench3d_imgui_commit}")
  endif()
  if(Freetype_FOUND AND EXISTS "${vzlab_bench3d_imgui_dir}/misc/freetype/imgui_freetype.cpp")
    add_library(vzlab_imgui_freetype STATIC "${vzlab_bench3d_imgui_dir}/misc/freetype/imgui_freetype.cpp")
    target_include_directories(vzlab_imgui_freetype PUBLIC "${vzlab_bench3d_imgui_dir}/misc/freetype")
    target_link_libraries(vzlab_imgui_freetype PUBLIC vzlab_imgui PRIVATE Freetype::Freetype)
    target_link_libraries(vzlab-bench-3d PRIVATE vzlab_imgui_freetype)
    target_compile_definitions(vzlab-bench-3d PRIVATE VZLAB_BENCH3D_HAS_FREETYPE=1)
    message(STATUS "vzlab-bench-3d: FreeType font rasterizer enabled (${FREETYPE_VERSION_STRING})")
  else()
    message(STATUS "vzlab-bench-3d: FreeType not found; using stb_truetype")
  endif()

  if(BUILD_TESTING)
    add_test(NAME bench3d.process-link-boundary
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/bench3d/check_boundary.py"
        --bin $<TARGET_FILE:vzlab-bench-3d>
        --src "${CMAKE_SOURCE_DIR}/apps/bench3d")
    set_tests_properties(bench3d.process-link-boundary PROPERTIES TIMEOUT 10)

    add_test(NAME bench3d.cli-usage
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/bench3d/cli_usage.py"
        --bin $<TARGET_FILE:vzlab-bench-3d>)
    set_tests_properties(bench3d.cli-usage PROPERTIES TIMEOUT 30)

    add_test(NAME bench3d.gl-smoke-llvmpipe
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/bench3d/gl_smoke.py"
        --bin $<TARGET_FILE:vzlab-bench-3d>
        --out "${CMAKE_BINARY_DIR}/bench3d-smoke")
    set_tests_properties(bench3d.gl-smoke-llvmpipe PROPERTIES TIMEOUT 30)

    add_test(NAME bench3d.vga-demo-smoke
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/bench3d/gl_smoke.py"
        --case vga-demo
        --bin $<TARGET_FILE:vzlab-bench-3d>
        --out "${CMAKE_BINARY_DIR}/bench3d-vga-smoke")
    set_tests_properties(bench3d.vga-demo-smoke PROPERTIES TIMEOUT 30)
  endif()
endif()
