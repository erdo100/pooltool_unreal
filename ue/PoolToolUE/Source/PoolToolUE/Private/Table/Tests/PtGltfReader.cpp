// Owner: C3 (tables and balls). See PtGltfReader.h.

#include "Table/Tests/PtGltfReader.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	/** A 4x4 matrix for column vectors: p' = M p, M[row][column]. */
	struct FMat4
	{
		double M[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

		FMat4 operator*(const FMat4& Other) const
		{
			FMat4 Out;
			for (int32 Row = 0; Row < 4; ++Row)
			{
				for (int32 Column = 0; Column < 4; ++Column)
				{
					double Sum = 0.0;
					for (int32 K = 0; K < 4; ++K)
					{
						Sum += M[Row][K] * Other.M[K][Column];
					}
					Out.M[Row][Column] = Sum;
				}
			}
			return Out;
		}

		FVector Apply(const FVector& P) const
		{
			return FVector(M[0][0] * P.X + M[0][1] * P.Y + M[0][2] * P.Z + M[0][3],
				M[1][0] * P.X + M[1][1] * P.Y + M[1][2] * P.Z + M[1][3],
				M[2][0] * P.X + M[2][1] * P.Y + M[2][2] * P.Z + M[2][3]);
		}
	};

	TArray<double> Numbers(const FJsonObject& Object, const TCHAR* Field)
	{
		TArray<double> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Object.TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				Out.Add(Value->AsNumber());
			}
		}
		return Out;
	}

	FMat4 NodeMatrix(const FJsonObject& Node)
	{
		FMat4 Out;
		const TArray<double> Matrix = Numbers(Node, TEXT("matrix"));
		if (Matrix.Num() == 16)
		{
			for (int32 Row = 0; Row < 4; ++Row)
			{
				for (int32 Column = 0; Column < 4; ++Column)
				{
					Out.M[Row][Column] = Matrix[Column * 4 + Row]; // column-major
				}
			}
			return Out;
		}
		TArray<double> Q = Numbers(Node, TEXT("rotation"));
		if (Q.Num() != 4)
		{
			Q = {0.0, 0.0, 0.0, 1.0};
		}
		TArray<double> S = Numbers(Node, TEXT("scale"));
		if (S.Num() != 3)
		{
			S = {1.0, 1.0, 1.0};
		}
		TArray<double> T = Numbers(Node, TEXT("translation"));
		if (T.Num() != 3)
		{
			T = {0.0, 0.0, 0.0};
		}
		const double X = Q[0];
		const double Y = Q[1];
		const double Z = Q[2];
		const double W = Q[3];
		const double R[3][3] = {
			{1 - 2 * (Y * Y + Z * Z), 2 * (X * Y - Z * W), 2 * (X * Z + Y * W)},
			{2 * (X * Y + Z * W), 1 - 2 * (X * X + Z * Z), 2 * (Y * Z - X * W)},
			{2 * (X * Z - Y * W), 2 * (Y * Z + X * W), 1 - 2 * (X * X + Y * Y)},
		};
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Column = 0; Column < 3; ++Column)
			{
				Out.M[Row][Column] = R[Row][Column] * S[Column];
			}
			Out.M[Row][3] = T[Row];
		}
		return Out;
	}
}

namespace PtGltf
{
	bool ReadMeshes(const FString& Path, TArray<FPtGltfNodeMesh>& Out, FString& OutError)
	{
		TArray<uint8> Data;
		if (!FFileHelper::LoadFileToArray(Data, *Path))
		{
			OutError = FString::Printf(TEXT("cannot read %s"), *Path);
			return false;
		}
		auto U32 = [&Data](int64 Offset) -> uint32
		{
			return Offset + 4 <= Data.Num() ? static_cast<uint32>(Data[Offset]) | (static_cast<uint32>(Data[Offset + 1]) << 8) | (static_cast<uint32>(Data[Offset + 2]) << 16) | (static_cast<uint32>(Data[Offset + 3]) << 24) : 0u;
		};
		if (Data.Num() < 20 || U32(0) != 0x46546C67u)
		{
			OutError = FString::Printf(TEXT("%s is not a binary glTF file"), *Path);
			return false;
		}
		TSharedPtr<FJsonObject> Document;
		int64 BinaryOffset = -1;
		int64 BinaryLength = 0;
		for (int64 Offset = 12; Offset + 8 <= Data.Num();)
		{
			const uint32 Length = U32(Offset);
			const uint32 Kind = U32(Offset + 4);
			if (Kind == 0x4E4F534Au)
			{
				const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Data.GetData() + Offset + 8), Length);
				const FString Json(Text.Length(), Text.Get());
				FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Document);
			}
			else if (Kind == 0x004E4942u)
			{
				BinaryOffset = Offset + 8;
				BinaryLength = Length;
			}
			Offset += 8 + static_cast<int64>(Length);
		}
		if (!Document.IsValid() || BinaryOffset < 0)
		{
			OutError = FString::Printf(TEXT("%s: no JSON or no binary chunk"), *Path);
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>& Nodes = Document->GetArrayField(TEXT("nodes"));
		const TArray<TSharedPtr<FJsonValue>>& Meshes = Document->GetArrayField(TEXT("meshes"));
		const TArray<TSharedPtr<FJsonValue>>& Accessors = Document->GetArrayField(TEXT("accessors"));
		const TArray<TSharedPtr<FJsonValue>>& Views = Document->GetArrayField(TEXT("bufferViews"));

		auto ReadPositions = [&](int32 AccessorIndex, const FMat4& World, TArray<FVector>& Positions) -> bool
		{
			const TSharedPtr<FJsonObject> Accessor = Accessors[AccessorIndex]->AsObject();
			if (Accessor->GetIntegerField(TEXT("componentType")) != 5126 || Accessor->GetStringField(TEXT("type")) != TEXT("VEC3"))
			{
				OutError = TEXT("POSITION is not float VEC3");
				return false;
			}
			const TSharedPtr<FJsonObject> View = Views[Accessor->GetIntegerField(TEXT("bufferView"))]->AsObject();
			int32 Stride = 12;
			View->TryGetNumberField(TEXT("byteStride"), Stride);
			int64 Start = 0;
			int64 AccessorOffset = 0;
			View->TryGetNumberField(TEXT("byteOffset"), Start);
			Accessor->TryGetNumberField(TEXT("byteOffset"), AccessorOffset);
			Start += AccessorOffset;
			const int64 Count = Accessor->GetIntegerField(TEXT("count"));
			if (Start + (Count - 1) * Stride + 12 > BinaryLength)
			{
				OutError = TEXT("accessor out of the binary chunk");
				return false;
			}
			for (int64 Index = 0; Index < Count; ++Index)
			{
				float Value[3];
				FMemory::Memcpy(Value, Data.GetData() + BinaryOffset + Start + Index * Stride, sizeof(Value));
				Positions.Add(World.Apply(FVector(Value[0], Value[1], Value[2])));
			}
			return true;
		};

		bool bOk = true;
		TFunction<void(int32, const FMat4&)> Visit = [&](int32 NodeIndex, const FMat4& Parent)
		{
			const TSharedPtr<FJsonObject> Node = Nodes[NodeIndex]->AsObject();
			const FMat4 World = Parent * NodeMatrix(*Node);
			int32 MeshIndex = INDEX_NONE;
			if (Node->TryGetNumberField(TEXT("mesh"), MeshIndex))
			{
				FPtGltfNodeMesh& Mesh = Out.AddDefaulted_GetRef();
				Node->TryGetStringField(TEXT("name"), Mesh.Name);
				for (const TSharedPtr<FJsonValue>& Primitive : Meshes[MeshIndex]->AsObject()->GetArrayField(TEXT("primitives")))
				{
					const TSharedPtr<FJsonObject> Attributes = Primitive->AsObject()->GetObjectField(TEXT("attributes"));
					bOk &= ReadPositions(Attributes->GetIntegerField(TEXT("POSITION")), World, Mesh.Positions);
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
			if (Node->TryGetArrayField(TEXT("children"), Children))
			{
				for (const TSharedPtr<FJsonValue>& Child : *Children)
				{
					Visit(static_cast<int32>(Child->AsNumber()), World);
				}
			}
		};

		int32 SceneIndex = 0;
		Document->TryGetNumberField(TEXT("scene"), SceneIndex);
		const TSharedPtr<FJsonObject> Scene = Document->GetArrayField(TEXT("scenes"))[SceneIndex]->AsObject();
		for (const TSharedPtr<FJsonValue>& Root : Scene->GetArrayField(TEXT("nodes")))
		{
			Visit(static_cast<int32>(Root->AsNumber()), FMat4());
		}
		return bOk;
	}
}

#endif
