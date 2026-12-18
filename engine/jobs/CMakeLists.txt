# Aether::Jobs - the job system (spec: a worker pool plus a task graph). Platform-independent.
aether_add_module(Jobs
    SOURCES
        include/aether/jobs/JobSystem.h
        src/JobSystem.cpp
    PUBLIC_DEPS
        Aether::Core)
find_package(Threads REQUIRED)
target_link_libraries(AetherJobs PUBLIC Threads::Threads)
