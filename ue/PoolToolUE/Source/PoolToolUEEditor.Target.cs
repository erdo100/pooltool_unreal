// The editor target: UnrealEditor-PoolToolUE.dll and UnrealEditor-PoolToolUEEditor.dll, loaded by
// UnrealEditor(-Cmd).exe with PoolToolUE.uproject. Built with ue\tools\build.ps1 (the default).

using UnrealBuildTool;

public class PoolToolUEEditorTarget : TargetRules
{
	public PoolToolUEEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "PoolToolUE", "PoolToolUEEditor" });
	}
}
