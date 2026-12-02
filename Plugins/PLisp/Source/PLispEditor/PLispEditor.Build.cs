using UnrealBuildTool;

public class PLispEditor : ModuleRules
{
	public PLispEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "UnrealEd", "EditorSubsystem", "PLispRuntime" });
		// On Mac a delay-loaded library is not passed on through PLispRuntime, so this module links it itself.
		PrivateDependencyModuleNames.AddRange(new string[] { "Projects", "PLispLib" });
	}
}
