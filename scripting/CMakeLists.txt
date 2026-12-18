# The C# engine API (AetherEngine.Scripting.dll), built with 'dotnet build' into bin/managed. The native host
# (engine/scripting, Aether::Scripting) loads it into CoreCLR; game script projects reference it through
# Aether.Scripts.props.
aether_add_dotnet_build(AetherScriptingApi
    PROJECT "${CMAKE_CURRENT_SOURCE_DIR}/AetherEngine.Scripting/AetherEngine.Scripting.csproj"
    OUTPUT "${CMAKE_BINARY_DIR}/bin/managed")
