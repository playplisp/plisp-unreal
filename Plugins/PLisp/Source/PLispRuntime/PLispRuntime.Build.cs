using UnrealBuildTool;

public class PLispRuntime : ModuleRules
{
	public PLispRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "DeveloperSettings", "PLispLib" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Projects" });

		// A packaged game reads its scripts and the prelude as loose files, as the editor does: stage them.
		RuntimeDependencies.Add("$(PluginDir)/Resources/Prelude/...", StagedFileType.NonUFS);
		if (Target.ProjectFile != null)
		{
			RuntimeDependencies.Add("$(ProjectDir)/Plisp/...", StagedFileType.NonUFS);
		}
	}
}
