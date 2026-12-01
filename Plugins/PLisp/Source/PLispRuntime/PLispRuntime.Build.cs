using UnrealBuildTool;

public class PLispRuntime : ModuleRules
{
	public PLispRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "PLispLib" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Projects" });
	}
}
