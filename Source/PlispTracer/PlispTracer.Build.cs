using UnrealBuildTool;

// The project needs one C++ module of its own so Unreal compiles the p'lisp source plugin with it.
public class PlispTracer : ModuleRules
{
	public PlispTracer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
