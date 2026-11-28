// The game target: PoolToolUE.exe (monolithic). Built with ue\tools\build.ps1 -Target Game.

using UnrealBuildTool;

public class PoolToolUETarget : TargetRules
{
	public PoolToolUETarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("PoolToolUE");
	}
}
