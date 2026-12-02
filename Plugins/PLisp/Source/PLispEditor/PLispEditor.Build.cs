using UnrealBuildTool;

public class PLispEditor : ModuleRules
{
	public PLispEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "UnrealEd", "PLispRuntime" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Projects" });
	}
}
