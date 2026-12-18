aether_add_executable(HelloRender
    FOLDER "Samples"
    SOURCES Main.cpp
    DEPS Aether::Engine)

if(AETHER_BUILD_TESTS)
    # Smoke test: start the renderer, draw 120 frames, exit with 0. Needs a GPU, so CI skips the 'smoke' label.
    add_test(NAME smoke.HelloRender COMMAND HelloRender --max-frames 120)
    set_tests_properties(smoke.HelloRender PROPERTIES LABELS "smoke" TIMEOUT 60)
endif()
