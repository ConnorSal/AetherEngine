aether_add_executable(HelloWindow
    FOLDER "Samples"
    SOURCES Main.cpp
    DEPS Aether::Engine)

if(AETHER_BUILD_TESTS)
    # Smoke test: open the window, run 120 frames, exit with 0. Label 'smoke' so headless CI can skip it.
    add_test(NAME smoke.HelloWindow COMMAND HelloWindow --max-frames 120)
    set_tests_properties(smoke.HelloWindow PROPERTIES LABELS "smoke" TIMEOUT 30)
endif()
