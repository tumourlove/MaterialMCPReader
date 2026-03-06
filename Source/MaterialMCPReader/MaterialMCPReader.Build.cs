using UnrealBuildTool;

public class MaterialMCPReader : ModuleRules
{
    public MaterialMCPReader(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine"
        });

        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "UnrealEd",
            "MaterialEditor",
            "RenderCore",
            "RHI",
            "Slate",
            "SlateCore",
            "Json",
            "JsonUtilities",
            "EditorScriptingUtilities"
        });
    }
}
