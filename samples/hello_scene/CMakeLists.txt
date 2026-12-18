aether_add_executable(HelloScene
    FOLDER "Samples"
    SOURCES Main.cpp
    DEPS Aether::Engine)

if(AETHER_BUILD_TESTS)
    # Smoke test: build, save, reload and draw the scene for 120 frames. Needs a GPU, so CI skips 'smoke'.
    # --reset so a scene file left by a previous run is rewritten.
    add_test(NAME smoke.HelloScene COMMAND HelloScene --reset --max-frames 120)
    set_tests_properties(smoke.HelloScene PROPERTIES LABELS "smoke" TIMEOUT 60)
endif()
