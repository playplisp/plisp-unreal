// The p'lisp C library (plisp.h, plisp_nrepl.h), prebuilt from the public playplisp/plisp sources by
// tools/build-plisp-capi.sh into Binaries/ThirdParty/PLispLib/<Platform>/.
using System.IO;
using UnrealBuildTool;

public class PLispLib : ModuleRules
{
	public PLispLib(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;
		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));

		string Bin = Path.Combine(PluginDirectory, "Binaries", "ThirdParty", "PLispLib");
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			string Dir = Path.Combine(Bin, "Win64");
			PublicAdditionalLibraries.Add(Path.Combine(Dir, "plisp_capi.dll.lib"));
			PublicDelayLoadDLLs.Add("plisp_capi.dll");
			RuntimeDependencies.Add("$(BinaryOutputDir)/plisp_capi.dll", Path.Combine(Dir, "plisp_capi.dll"));
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			string Lib = Path.Combine(Bin, "Mac", "libplisp_capi.dylib");
			PublicDelayLoadDLLs.Add(Lib);
			RuntimeDependencies.Add(Lib);
		}
		else if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			// Linux has no delay-loading: link the .so and ship it beside the module.
			string Lib = Path.Combine(Bin, "Linux", "libplisp_capi.so");
			PublicAdditionalLibraries.Add(Lib);
			RuntimeDependencies.Add(Lib);
		}
	}
}
