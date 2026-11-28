// Module rules of PoolToolUEEditor: editor-only C++ (asset helpers callable from editor
// Python, commandlets, editor automation tests). Shared file (owner: the integrator).
// A package that adds editor code puts it in Private/<Area>/ and asks the integrator
// for any module it needs beyond the list below.

using UnrealBuildTool;

public class PoolToolUEEditor : ModuleRules
{
	public PoolToolUEEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"PoolToolUE",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"UnrealEd",
			"AssetTools",
			"EditorScriptingUtilities",
			"Json",
			"Slate",
			"SlateCore",
		});
	}
}
