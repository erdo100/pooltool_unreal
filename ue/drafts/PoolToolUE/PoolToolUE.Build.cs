// DRAFT (wave A, package A4): not compiled, not tested. B1 creates the real module
// and its Build.cs; this shows only what PoolToolCore and the protocol code need.

using System.IO;
using UnrealBuildTool;

public class PoolToolUE : ModuleRules
{
	// Where ue/PoolToolCore is, seen from this module's folder. With the module at
	// ue/PoolToolUE/Source/PoolToolUE (B1's choice decides), it is three levels up.
	private const string PoolToolCoreFromModule = "../../../PoolToolCore";

	public PoolToolUE(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20; // PoolToolCore uses std::span

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "Json" });

		string CoreDir = Path.GetFullPath(Path.Combine(ModuleDirectory, PoolToolCoreFromModule));
		PublicIncludePaths.Add(Path.Combine(CoreDir, "include"));
		PrivateIncludePaths.Add(Path.Combine(CoreDir, "src")); // PoolToolCoreUnity.inl
	}
}
