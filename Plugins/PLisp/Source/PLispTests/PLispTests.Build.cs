using UnrealBuildTool;

public class PLispTests : ModuleRules
{
	public PLispTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "UnrealEd", "PLispRuntime", "PLispEditor" });
	}
}
