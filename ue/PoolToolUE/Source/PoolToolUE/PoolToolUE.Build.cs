// Module rules of PoolToolUE, the runtime module every wave C package writes into.
//
// Shared file (owner: the integrator). The dependency list below is complete for
// wave C on purpose, so that no package has to edit this file: WebSockets (C1),
// UMG/Slate (C6, C7, C13), EnhancedInput (C8), ProceduralMeshComponent and the
// geometry modules (C3), RenderCore/RHI/ImageWrapper (C14), DeveloperSettings (C7).
// A package that needs another module asks the integrator (needs_from_others).

using System.IO;
using UnrealBuildTool;

public class PoolToolUE : ModuleRules
{
	// ue/PoolToolCore seen from ue/PoolToolUE/Source/PoolToolUE. The engine-independent
	// sources are compiled into this module from there (Private/Core/PoolToolCoreUnity.cpp),
	// never copied: the standalone tests in ue/PoolToolCore stay the single source.
	private const string PoolToolCoreFromModule = "../../../PoolToolCore";

	public PoolToolUE(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20; // PoolToolCore uses std::span

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"Json",
			"JsonUtilities",
			"UMG",
			"Slate",
			"SlateCore",
			"ProceduralMeshComponent",
			"GeometryCore",
			"GeometryFramework",
			"GeometryScriptingCore",
			"DeveloperSettings",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"WebSockets",
			"RenderCore",
			"RHI",
			"ImageCore",
			"ImageWrapper",
			"Projects",
			"ApplicationCore",
		});

		string CoreDir = Path.GetFullPath(Path.Combine(ModuleDirectory, PoolToolCoreFromModule));
		PublicIncludePaths.Add(Path.Combine(CoreDir, "include"));
		PrivateIncludePaths.Add(Path.Combine(CoreDir, "src")); // PoolToolCoreUnity.inl
	}
}
