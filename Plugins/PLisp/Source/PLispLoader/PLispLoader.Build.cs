// Loads the p'lisp library before PLispRuntime on Linux (see PLispLoaderModule.cpp). No other module depends on it.
using UnrealBuildTool;

public class PLispLoader : ModuleRules
{
	public PLispLoader(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "Projects" });
	}
}
