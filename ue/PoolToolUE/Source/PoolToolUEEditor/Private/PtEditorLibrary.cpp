// Editor module (owner: the integrator).

#include "PtEditorLibrary.h"

#include "AssetCompilingManager.h"
#include "Core/PtLaunch.h"
#include "ShaderCompiler.h"

int32 UPtEditorLibrary::GetNumRemainingShaderJobs()
{
	return GShaderCompilingManager != nullptr ? GShaderCompilingManager->GetNumRemainingJobs() : 0;
}

int32 UPtEditorLibrary::GetNumRemainingAssetCompilations()
{
	return FAssetCompilingManager::Get().GetNumRemainingAssets();
}

void UPtEditorLibrary::FinishAllCompilation()
{
	FAssetCompilingManager::Get().FinishAllCompilation();
	if (GShaderCompilingManager != nullptr)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
}

FString UPtEditorLibrary::GetRepositoryRoot()
{
	return PtLaunch::GetRepositoryRoot();
}
