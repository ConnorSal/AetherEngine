# Aether::Reflection - type metadata, the format-neutral DataNode tree, the YAML-style text format and the
# reflection-driven serializer. Platform-independent.
aether_add_module(Reflection
    SOURCES
        include/aether/reflection/AssetRef.h
        include/aether/reflection/DataNode.h
        include/aether/reflection/DynamicType.h
        include/aether/reflection/Serialize.h
        include/aether/reflection/TypeId.h
        include/aether/reflection/TypeInfo.h
        include/aether/reflection/Yaml.h
        src/AssetRef.cpp
        src/DataNode.cpp
        src/DynamicType.cpp
        src/Serialize.cpp
        src/TypeRegistry.cpp
        src/Yaml.cpp
    PUBLIC_DEPS
        Aether::Core)
