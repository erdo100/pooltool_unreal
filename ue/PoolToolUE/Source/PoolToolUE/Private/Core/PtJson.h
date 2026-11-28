// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.
//
// Strict reading and plain writing of protocol fields on FJsonObject, shared by every
// FromJson/ToJson in PtProtocol.cpp.
//
// Why not FJsonObject::TryGetNumberField and friends: they convert between types (a
// boolean or a numeric string reads as a number, a number as a string), which the
// protocol forbids. FPtJsonReader checks FJsonValue::Type itself.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Core/PtProtocol.h"

/**
 * Reads the fields of one JSON object. Every call after the first error does nothing,
 * so a FromJson reads all fields in a row and asks Finish() once.
 */
class FPtJsonReader
{
public:
	explicit FPtJsonReader(const FJsonObject& InJson);

	// Required: missing or null is an error.
	void Number(const TCHAR* Name, double& Out);
	void Integer(const TCHAR* Name, int32& Out);
	void Integer(const TCHAR* Name, int64& Out);
	void Bool(const TCHAR* Name, bool& Out);
	void String(const TCHAR* Name, FString& Out);
	void Vec2(const TCHAR* Name, FPtVec2& Out);
	void Vec3(const TCHAR* Name, PoolToolCore::PtVector& Out);
	void Strings(const TCHAR* Name, TArray<FString>& Out);
	void Numbers(const TCHAR* Name, TArray<double>& Out);
	/** An array of [a, b] pairs. */
	void Vec2List(const TCHAR* Name, TArray<FVector2D>& Out);
	/** [r, g, b]. */
	void Rgb(const TCHAR* Name, FPtRgb& Out);
	void NumberMap(const TCHAR* Name, TMap<FString, double>& Out);
	template <class T> void Object(const TCHAR* Name, T& Out);
	template <class T> void Objects(const TCHAR* Name, TArray<T>& Out);

	// Envelope keys (protocol.decode): if present, a non-negative integer or a boolean;
	// null is an error, as in Python.
	void OptionalCount(const TCHAR* Name, TOptional<int64>& Out);
	void OptionalFlag(const TCHAR* Name, bool& InOutDefault);

	// Optional, or "X or null": missing or null leaves Out unset (or at its default).
	void OptionalNumber(const TCHAR* Name, TOptional<double>& Out);
	void OptionalBool(const TCHAR* Name, bool& InOutDefault);
	void OptionalString(const TCHAR* Name, TOptional<FString>& Out);
	void OptionalStrings(const TCHAR* Name, TOptional<TArray<FString>>& Out);
	void OptionalVec3(const TCHAR* Name, TOptional<PoolToolCore::PtVector>& Out);
	void OptionalBool(const TCHAR* Name, TOptional<bool>& Out);
	template <class T> void OptionalObject(const TCHAR* Name, TOptional<T>& Out);
	template <class T> void OptionalObjects(const TCHAR* Name, TOptional<TArray<T>>& Out);
	/** An object whose values are all objects of type T, keyed by name. */
	template <class T> void OptionalObjectMap(const TCHAR* Name, TOptional<TMap<FString, T>>& Out);
	/** Whether the field is present at all (null counts as present). */
	bool Has(const TCHAR* Name) const;

	/** True if every read succeeded; otherwise false with OutError set to the first error. */
	bool Finish(FString& OutError) const;

private:
	/** The field's value if present and not null; sets the error if bRequired and it is not. */
	TSharedPtr<FJsonValue> Field(const TCHAR* Name, bool bRequired);
	/** Whether Value has type Expected; sets the error if not. */
	bool Expect(const TSharedPtr<FJsonValue>& Value, EJson Expected, const TCHAR* Name, const TCHAR* What);
	bool ReadInteger(const TCHAR* Name, double Min, double Max, double& Out);
	bool ReadNumberArray(const TCHAR* Name, int32 Count, double* Out);
	void Fail(const FString& Message);

	template <class T> bool ReadObject(const TCHAR* Name, const TSharedPtr<FJsonValue>& Value, T& Out);
	template <class T> bool ReadObjects(const TCHAR* Name, const TSharedPtr<FJsonValue>& Value, TArray<T>& Out);

	const FJsonObject& Json;
	FString Error;
};

/** Values to put into an FJsonObject with SetField. */
namespace PtJson
{
	TSharedPtr<FJsonValue> Number(double Value);
	/** An integer field (id, index, count): must come out without a fraction, see README. */
	TSharedPtr<FJsonValue> Integer(int64 Value);
	TSharedPtr<FJsonValue> Bool(bool bValue);
	TSharedPtr<FJsonValue> String(const FString& Value);
	TSharedPtr<FJsonValue> Null();
	TSharedPtr<FJsonValue> Vec2(const FPtVec2& Value);
	TSharedPtr<FJsonValue> Vec3(const PoolToolCore::PtVector& Value);
	TSharedPtr<FJsonValue> Strings(const TArray<FString>& Values);
	TSharedPtr<FJsonValue> Numbers(const TArray<double>& Values);
	TSharedPtr<FJsonValue> Vec2List(const TArray<FVector2D>& Values);
	TSharedPtr<FJsonValue> Rgb(const FPtRgb& Value);
	TSharedPtr<FJsonValue> NumberMap(const TMap<FString, double>& Values);
	TSharedPtr<FJsonValue> OptionalString(const TOptional<FString>& Value);

	template <class T>
	TSharedPtr<FJsonValue> Object(const T& Value)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Value.ToJson(*Json);
		return MakeShared<FJsonValueObject>(Json);
	}

	template <class T>
	TSharedPtr<FJsonValue> Objects(const TArray<T>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> Items;
		Items.Reserve(Values.Num());
		for (const T& Value : Values)
		{
			Items.Add(Object(Value));
		}
		return MakeShared<FJsonValueArray>(Items);
	}

	/** Object(Value) if set, else null. */
	template <class T>
	TSharedPtr<FJsonValue> OptionalObject(const TOptional<T>& Value)
	{
		return Value.IsSet() ? Object(Value.GetValue()) : Null();
	}

	/** An object of objects, keyed by name. */
	template <class T>
	TSharedPtr<FJsonValue> ObjectMap(const TMap<FString, T>& Values)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		for (const TPair<FString, T>& Entry : Values)
		{
			Json->SetField(Entry.Key, Object(Entry.Value));
		}
		return MakeShared<FJsonValueObject>(Json);
	}
}

// ---------------------------------------------------------------------------------
// Templates of FPtJsonReader

template <class T>
bool FPtJsonReader::ReadObject(const TCHAR* Name, const TSharedPtr<FJsonValue>& Value, T& Out)
{
	if (!Expect(Value, EJson::Object, Name, TEXT("an object")))
	{
		return false;
	}
	FString Inner;
	if (!T::FromJson(*Value->AsObject(), Out, Inner))
	{
		Fail(FString::Printf(TEXT("in '%s': %s"), Name, *Inner));
		return false;
	}
	return true;
}

template <class T>
bool FPtJsonReader::ReadObjects(const TCHAR* Name, const TSharedPtr<FJsonValue>& Value, TArray<T>& Out)
{
	if (!Expect(Value, EJson::Array, Name, TEXT("an array of objects")))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
	Out.Reset();
	Out.Reserve(Items.Num());
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		const TSharedPtr<FJsonValue>& Item = Items[Index];
		if (!Item.IsValid() || Item->Type != EJson::Object)
		{
			Fail(FString::Printf(TEXT("field '%s', item %d must be an object"), Name, Index));
			return false;
		}
		FString Inner;
		T Parsed;
		if (!T::FromJson(*Item->AsObject(), Parsed, Inner))
		{
			Fail(FString::Printf(TEXT("in '%s', item %d: %s"), Name, Index, *Inner));
			return false;
		}
		Out.Add(MoveTemp(Parsed));
	}
	return true;
}

template <class T>
void FPtJsonReader::Object(const TCHAR* Name, T& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (Value.IsValid())
	{
		ReadObject(Name, Value, Out);
	}
}

template <class T>
void FPtJsonReader::Objects(const TCHAR* Name, TArray<T>& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (Value.IsValid())
	{
		ReadObjects(Name, Value, Out);
	}
}

template <class T>
void FPtJsonReader::OptionalObject(const TCHAR* Name, TOptional<T>& Out)
{
	Out.Reset();
	const TSharedPtr<FJsonValue> Value = Field(Name, false);
	if (!Value.IsValid())
	{
		return;
	}
	T Parsed;
	if (ReadObject(Name, Value, Parsed))
	{
		Out = MoveTemp(Parsed);
	}
}

template <class T>
void FPtJsonReader::OptionalObjectMap(const TCHAR* Name, TOptional<TMap<FString, T>>& Out)
{
	Out.Reset();
	const TSharedPtr<FJsonValue> Value = Field(Name, false);
	if (!Value.IsValid() || !Expect(Value, EJson::Object, Name, TEXT("an object of objects")))
	{
		return;
	}
	TMap<FString, T> Parsed;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Value->AsObject()->Values)
	{
		const FString Key = FString::Printf(TEXT("%s.%s"), Name, *Entry.Key);
		T Item;
		if (!ReadObject(*Key, Entry.Value, Item))
		{
			return;
		}
		Parsed.Add(Entry.Key, MoveTemp(Item));
	}
	Out = MoveTemp(Parsed);
}

template <class T>
void FPtJsonReader::OptionalObjects(const TCHAR* Name, TOptional<TArray<T>>& Out)
{
	Out.Reset();
	const TSharedPtr<FJsonValue> Value = Field(Name, false);
	if (!Value.IsValid())
	{
		return;
	}
	TArray<T> Parsed;
	if (ReadObjects(Name, Value, Parsed))
	{
		Out = MoveTemp(Parsed);
	}
}
