// Owner: C3 (tables and balls). See PtTableMaterials.h.

#include "Table/PtTableMaterials.h"

#include "Core/PtLog.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"

namespace
{
	const TCHAR* BasicShapeMaterial = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
}

namespace PtTableMaterials
{
	FString ParentPath(EPtSurfaceKind Kind)
	{
		const TCHAR* Name = TEXT("M_PtPaint");
		switch (Kind)
		{
		case EPtSurfaceKind::Cloth: Name = TEXT("M_PtCloth"); break;
		case EPtSurfaceKind::Wood: Name = TEXT("M_PtWood"); break;
		case EPtSurfaceKind::Paint: Name = TEXT("M_PtPaint"); break;
		case EPtSurfaceKind::Emissive: Name = TEXT("M_PtEmissive"); break;
		}
		return FString::Printf(TEXT("/Game/PoolTool/Materials/%s.%s"), Name, Name);
	}

	UObject* LoadIfExists(const FString& ObjectPath)
	{
		const FString Package = FPackageName::ObjectPathToPackageName(ObjectPath);
		if (Package.IsEmpty() || !FPackageName::DoesPackageExist(Package))
		{
			return nullptr;
		}
		return StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath);
	}

	void LogMissing(const FString& Message)
	{
		if (GIsAutomationTesting)
		{
			UE_LOG(LogPoolTool, Display, TEXT("%s"), *Message);
		}
		else
		{
			UE_LOG(LogPoolTool, Warning, TEXT("%s"), *Message);
		}
	}

	UMaterialInterface* Parent(EPtSurfaceKind Kind, bool* bOutIsOwn)
	{
		if (UMaterialInterface* Own = Cast<UMaterialInterface>(LoadIfExists(ParentPath(Kind))))
		{
			if (bOutIsOwn != nullptr)
			{
				*bOutIsOwn = true;
			}
			return Own;
		}
		static bool bWarned = false;
		if (!bWarned)
		{
			bWarned = true;
			LogMissing(FString::Printf(TEXT("[Table] %s is missing (run ue\\tools\\rebuild_assets.ps1); the table uses plain colours"), *ParentPath(Kind)));
		}
		if (bOutIsOwn != nullptr)
		{
			*bOutIsOwn = false;
		}
		return LoadObject<UMaterialInterface>(nullptr, BasicShapeMaterial);
	}

	UMaterialInstanceDynamic* Make(UObject* Outer, const FPtSurfaceLook& Look)
	{
		bool bOwn = false;
		UMaterialInterface* Material = Parent(Look.Kind, &bOwn);
		if (Material == nullptr)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Material, Outer);
		if (!bOwn)
		{
			Instance->SetVectorParameterValue(TEXT("Color"), Look.Color);
			return Instance;
		}
		Instance->SetVectorParameterValue(TEXT("BaseColor"), Look.Kind == EPtSurfaceKind::Emissive ? Look.Color * 0.2f : Look.Color);
		Instance->SetScalarParameterValue(TEXT("Roughness"), Look.Roughness);
		switch (Look.Kind)
		{
		case EPtSurfaceKind::Cloth:
			Instance->SetScalarParameterValue(TEXT("Specular"), Look.Specular);
			Instance->SetScalarParameterValue(TEXT("TextureScale"), Look.TextureScale);
			break;
		case EPtSurfaceKind::Wood:
			Instance->SetVectorParameterValue(TEXT("GrainColor"), Look.GrainColor);
			Instance->SetScalarParameterValue(TEXT("GrainPivot"), Look.GrainPivot);
			Instance->SetScalarParameterValue(TEXT("GrainContrast"), Look.GrainContrast);
			Instance->SetScalarParameterValue(TEXT("TextureScale"), Look.TextureScale);
			Instance->SetScalarParameterValue(TEXT("Specular"), Look.Specular);
			Instance->SetScalarParameterValue(TEXT("ClearCoat"), Look.Coat);
			Instance->SetScalarParameterValue(TEXT("ClearCoatRoughness"), Look.CoatRoughness);
			break;
		case EPtSurfaceKind::Paint:
			Instance->SetScalarParameterValue(TEXT("Metallic"), Look.Metallic);
			Instance->SetScalarParameterValue(TEXT("Specular"), Look.Specular);
			Instance->SetScalarParameterValue(TEXT("ClearCoat"), Look.Coat);
			Instance->SetScalarParameterValue(TEXT("ClearCoatRoughness"), Look.CoatRoughness);
			break;
		case EPtSurfaceKind::Emissive:
			Instance->SetVectorParameterValue(TEXT("EmissiveColor"), Look.Color);
			Instance->SetScalarParameterValue(TEXT("EmissiveStrength"), Look.Emissive);
			break;
		}
		return Instance;
	}
}
