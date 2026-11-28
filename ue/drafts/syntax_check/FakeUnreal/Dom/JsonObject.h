// STAND-IN, NOT UNREAL (see ../CoreMinimal.h): the parts of Unreal's FJsonObject the
// drafts use. (UE 5.5+ takes FStringView field names; a TCHAR literal works with both.)

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"

class FJsonObject
{
public:
	TMap<FString, TSharedPtr<FJsonValue>> Values;

	TSharedPtr<FJsonValue> TryGetField(const FString& FieldName) const
	{
		const TSharedPtr<FJsonValue>* Found = Values.Find(FieldName);
		return Found ? *Found : TSharedPtr<FJsonValue>();
	}

	bool HasField(const FString& FieldName) const { return Values.Find(FieldName) != nullptr; }

	void SetField(const FString& FieldName, const TSharedPtr<FJsonValue>& Value) { Values.Add(FieldName, Value); }
};
