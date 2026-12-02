using UnrealBuildTool;

public class PlispTracerTarget : TargetRules
{
	public PlispTracerTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("PlispTracer");
	}
}
