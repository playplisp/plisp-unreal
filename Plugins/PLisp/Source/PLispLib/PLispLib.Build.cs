// The p'lisp C library (plisp.h, plisp_nrepl.h), prebuilt from the public playplisp/plisp sources by
// tools/build-plisp-capi.sh into Binaries/ThirdParty/PLispLib/<Platform>/ (tools/make-fab-zip.sh moves it to lib/).
using System.IO;
using UnrealBuildTool;

public class PLispLib : ModuleRules
{
	public PLispLib(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;
		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));

		// The library comes from Source/PLispLib/lib/<Platform>/ (the Fab package: Fab drops Binaries/) or, in a
		// checkout, from Binaries/ThirdParty/PLispLib/<Platform>/ (tools/build-plisp-capi.sh). Either way the build
		// copies it next to the plugin's modules, $(BinaryOutputDir), where the runtime module looks first.
		string Plat = Target.Platform == UnrealTargetPlatform.Win64 ? "Win64"
			: Target.Platform == UnrealTargetPlatform.Mac ? "Mac"
			: Target.Platform == UnrealTargetPlatform.Linux ? "Linux" : null;
		if (Plat == null)
		{
			return;
		}
		string Dir = Path.Combine(ModuleDirectory, "lib", Plat);
		if (!Directory.Exists(Dir))
		{
			Dir = Path.Combine(PluginDirectory, "Binaries", "ThirdParty", "PLispLib", Plat);
		}
		if (Plat == "Win64")
		{
			PublicAdditionalLibraries.Add(Path.Combine(Dir, "plisp_capi.dll.lib"));
			PublicDelayLoadDLLs.Add("plisp_capi.dll");
			RuntimeDependencies.Add("$(BinaryOutputDir)/plisp_capi.dll", Path.Combine(Dir, "plisp_capi.dll"));
		}
		else if (Plat == "Mac")
		{
			string Lib = Path.Combine(Dir, "libplisp_capi.dylib");
			PublicDelayLoadDLLs.Add(Lib);
			RuntimeDependencies.Add("$(BinaryOutputDir)/libplisp_capi.dylib", Lib);
		}
		else
		{
			// Linux has no delay-loading: link the .so and ship it beside the module.
			string Lib = Path.Combine(Dir, "libplisp_capi.so");
			PublicAdditionalLibraries.Add(Lib);
			RuntimeDependencies.Add("$(BinaryOutputDir)/libplisp_capi.so", Lib);
		}
	}
}
