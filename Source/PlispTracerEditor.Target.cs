using UnrealBuildTool;

public class PlispTracerEditorTarget : TargetRules
{
	public PlispTracerEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("PlispTracer");
	}
}
