// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.

#include "Core/PtJson.h"

// ---------------------------------------------------------------------------------
// FPtJsonReader

FPtJsonReader::FPtJsonReader(const FJsonObject& InJson)
	: Json(InJson)
{
}

bool FPtJsonReader::Finish(FString& OutError) const
{
	if (Error.IsEmpty())
	{
		return true;
	}
	OutError = Error;
	return false;
}

void FPtJsonReader::Fail(const FString& Message)
{
	if (Error.IsEmpty())
	{
		Error = Message;
	}
}

TSharedPtr<FJsonValue> FPtJsonReader::Field(const TCHAR* Name, bool bRequired)
{
	if (!Error.IsEmpty())
	{
		return nullptr;
	}
	TSharedPtr<FJsonValue> Value = Json.TryGetField(Name);
	if (!Value.IsValid() || Value->Type == EJson::Null)
	{
		if (bRequired)
		{
			Fail(FString::Printf(TEXT("missing field '%s'"), Name));
		}
		return nullptr;
	}
	return Value;
}

bool FPtJsonReader::Expect(const TSharedPtr<FJsonValue>& Value, EJson Expected, const TCHAR* Name, const TCHAR* What)
{
	if (Value.IsValid() && Value->Type == Expected)
	{
		return true;
	}
	Fail(FString::Printf(TEXT("field '%s' must be %s"), Name, What));
	return false;
}

void FPtJsonReader::Number(const TCHAR* Name, double& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (Value.IsValid() && Expect(Value, EJson::Number, Name, TEXT("a number")))
	{
		Out = Value->AsNumber();
	}
}

bool FPtJsonReader::ReadInteger(const TCHAR* Name, double Min, double Max, double& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (!Value.IsValid() || !Expect(Value, EJson::Number, Name, TEXT("an integer")))
	{
		return false;
	}
	const double Number = Value->AsNumber();
	if (!FMath::IsFinite(Number) || FMath::FloorToDouble(Number) != Number || Number < Min || Number > Max)
	{
		Fail(FString::Printf(TEXT("field '%s' must be an integer from %.0f to %.0f, got %.17g"), Name, Min, Max, Number));
		return false;
	}
	Out = Number;
	return true;
}

void FPtJsonReader::Integer(const TCHAR* Name, int32& Out)
{
	double Number = 0.0;
	if (ReadInteger(Name, static_cast<double>(MIN_int32), static_cast<double>(MAX_int32), Number))
	{
		Out = static_cast<int32>(Number);
	}
}

void FPtJsonReader::Integer(const TCHAR* Name, int64& Out)
{
	// JSON numbers are doubles here: integers are exact up to 2^53.
	constexpr double Exact = 9007199254740992.0;
	double Number = 0.0;
	if (ReadInteger(Name, -Exact, Exact, Number))
	{
		Out = static_cast<int64>(Number);
	}
}

void FPtJsonReader::Bool(const TCHAR* Name, bool& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (Value.IsValid() && Expect(Value, EJson::Boolean, Name, TEXT("a boolean")))
	{
		Out = Value->AsBool();
	}
}

void FPtJsonReader::String(const TCHAR* Name, FString& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (Value.IsValid() && Expect(Value, EJson::String, Name, TEXT("a string")))
	{
		Out = Value->AsString();
	}
}

bool FPtJsonReader::ReadNumberArray(const TCHAR* Name, int32 Count, double* Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (!Value.IsValid() || !Expect(Value, EJson::Array, Name, TEXT("an array of numbers")))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
	if (Items.Num() != Count)
	{
		Fail(FString::Printf(TEXT("field '%s' must have %d numbers, got %d"), Name, Count, Items.Num()));
		return false;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (!Items[Index].IsValid() || Items[Index]->Type != EJson::Number)
		{
			Fail(FString::Printf(TEXT("field '%s', item %d must be a number"), Name, Index));
			return false;
		}
		Out[Index] = Items[Index]->AsNumber();
	}
	return true;
}

void FPtJsonReader::Vec2(const TCHAR* Name, FPtVec2& Out)
{
	double Values[2] = {0.0, 0.0};
	if (ReadNumberArray(Name, 2, Values))
	{
		Out = FPtVec2{Values[0], Values[1]};
	}
}

void FPtJsonReader::Vec3(const TCHAR* Name, PoolToolCore::PtVector& Out)
{
	double Values[3] = {0.0, 0.0, 0.0};
	if (ReadNumberArray(Name, 3, Values))
	{
		Out = PoolToolCore::PtVector{Values[0], Values[1], Values[2]};
	}
}

void FPtJsonReader::Strings(const TCHAR* Name, TArray<FString>& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (!Value.IsValid() || !Expect(Value, EJson::Array, Name, TEXT("an array of strings")))
	{
		return;
	}
	const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
	TArray<FString> Parsed;
	Parsed.Reserve(Items.Num());
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		if (!Items[Index].IsValid() || Items[Index]->Type != EJson::String)
		{
			Fail(FString::Printf(TEXT("field '%s', item %d must be a string"), Name, Index));
			return;
		}
		Parsed.Add(Items[Index]->AsString());
	}
	Out = MoveTemp(Parsed);
}

void FPtJsonReader::Numbers(const TCHAR* Name, TArray<double>& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (!Value.IsValid() || !Expect(Value, EJson::Array, Name, TEXT("an array of numbers")))
	{
		return;
	}
	const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
	TArray<double> Parsed;
	Parsed.Reserve(Items.Num());
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		if (!Items[Index].IsValid() || Items[Index]->Type != EJson::Number)
		{
			Fail(FString::Printf(TEXT("field '%s', item %d must be a number"), Name, Index));
			return;
		}
		Parsed.Add(Items[Index]->AsNumber());
	}
	Out = MoveTemp(Parsed);
}

void FPtJsonReader::Vec2List(const TCHAR* Name, TArray<FVector2D>& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (!Value.IsValid() || !Expect(Value, EJson::Array, Name, TEXT("an array of [a, b] pairs")))
	{
		return;
	}
	const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
	TArray<FVector2D> Parsed;
	Parsed.Reserve(Items.Num());
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		const TSharedPtr<FJsonValue>& Item = Items[Index];
		const bool bPair = Item.IsValid() && Item->Type == EJson::Array && Item->AsArray().Num() == 2 &&
			Item->AsArray()[0].IsValid() && Item->AsArray()[0]->Type == EJson::Number &&
			Item->AsArray()[1].IsValid() && Item->AsArray()[1]->Type == EJson::Number;
		if (!bPair)
		{
			Fail(FString::Printf(TEXT("field '%s', item %d must be a pair of numbers"), Name, Index));
			return;
		}
		Parsed.Add(FVector2D(Item->AsArray()[0]->AsNumber(), Item->AsArray()[1]->AsNumber()));
	}
	Out = MoveTemp(Parsed);
}

void FPtJsonReader::Rgb(const TCHAR* Name, FPtRgb& Out)
{
	double Values[3] = {0.0, 0.0, 0.0};
	if (ReadNumberArray(Name, 3, Values))
	{
		Out = FPtRgb{Values[0], Values[1], Values[2]};
	}
}

void FPtJsonReader::NumberMap(const TCHAR* Name, TMap<FString, double>& Out)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, true);
	if (!Value.IsValid() || !Expect(Value, EJson::Object, Name, TEXT("an object of numbers")))
	{
		return;
	}
	TMap<FString, double> Parsed;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Value->AsObject()->Values)
	{
		if (!Entry.Value.IsValid() || Entry.Value->Type != EJson::Number)
		{
			Fail(FString::Printf(TEXT("field '%s', key '%s' must be a number"), Name, *Entry.Key));
			return;
		}
		Parsed.Add(Entry.Key, Entry.Value->AsNumber());
	}
	Out = MoveTemp(Parsed);
}

void FPtJsonReader::OptionalCount(const TCHAR* Name, TOptional<int64>& Out)
{
	Out.Reset();
	if (Error.IsEmpty() && Json.HasField(Name))
	{
		int64 Count = 0;
		Integer(Name, Count); // null is "missing field" here, an error as in Python
		if (Error.IsEmpty() && Count < 0)
		{
			Fail(FString::Printf(TEXT("'%s' must be a non-negative integer"), Name));
		}
		if (Error.IsEmpty())
		{
			Out = Count;
		}
	}
}

void FPtJsonReader::OptionalFlag(const TCHAR* Name, bool& InOutDefault)
{
	if (Error.IsEmpty() && Json.HasField(Name))
	{
		Bool(Name, InOutDefault);
	}
}

void FPtJsonReader::OptionalNumber(const TCHAR* Name, TOptional<double>& Out)
{
	Out.Reset();
	const TSharedPtr<FJsonValue> Value = Field(Name, false);
	if (Value.IsValid() && Expect(Value, EJson::Number, Name, TEXT("a number or null")))
	{
		Out = Value->AsNumber();
	}
}

void FPtJsonReader::OptionalBool(const TCHAR* Name, bool& InOutDefault)
{
	const TSharedPtr<FJsonValue> Value = Field(Name, false);
	if (Value.IsValid() && Expect(Value, EJson::Boolean, Name, TEXT("a boolean or null")))
	{
		InOutDefault = Value->AsBool();
	}
}

void FPtJsonReader::OptionalBool(const TCHAR* Name, TOptional<bool>& Out)
{
	Out.Reset();
	const TSharedPtr<FJsonValue> Value = Field(Name, false);
	if (Value.IsValid() && Expect(Value, EJson::Boolean, Name, TEXT("a boolean or null")))
	{
		Out = Value->AsBool();
	}
}

bool FPtJsonReader::Has(const TCHAR* Name) const
{
	return Json.HasField(Name);
}

void FPtJsonReader::OptionalString(const TCHAR* Name, TOptional<FString>& Out)
{
	Out.Reset();
	const TSharedPtr<FJsonValue> Value = Field(Name, false);
	if (Value.IsValid() && Expect(Value, EJson::String, Name, TEXT("a string or null")))
	{
		Out = Value->AsString();
	}
}

void FPtJsonReader::OptionalStrings(const TCHAR* Name, TOptional<TArray<FString>>& Out)
{
	Out.Reset();
	if (Field(Name, false).IsValid())
	{
		TArray<FString> Parsed;
		Strings(Name, Parsed);
		if (Error.IsEmpty())
		{
			Out = MoveTemp(Parsed);
		}
	}
}

void FPtJsonReader::OptionalVec3(const TCHAR* Name, TOptional<PoolToolCore::PtVector>& Out)
{
	Out.Reset();
	if (Field(Name, false).IsValid())
	{
		PoolToolCore::PtVector Parsed;
		Vec3(Name, Parsed);
		if (Error.IsEmpty())
		{
			Out = Parsed;
		}
	}
}

// ---------------------------------------------------------------------------------
// PtJson

namespace PtJson
{
	TSharedPtr<FJsonValue> Number(double Value)
	{
		return MakeShared<FJsonValueNumber>(Value);
	}

	TSharedPtr<FJsonValue> Integer(int64 Value)
	{
		// UNTESTED: TJsonWriter is expected to print an integral double without a
		// fraction ("1", not "1.0"); ptserver refuses a fractional id, re or index. If it
		// does not, write FJsonValueNumberString(FString::Printf(TEXT("%lld"), Value)).
		return MakeShared<FJsonValueNumber>(static_cast<double>(Value));
	}

	TSharedPtr<FJsonValue> Bool(bool bValue)
	{
		return MakeShared<FJsonValueBoolean>(bValue);
	}

	TSharedPtr<FJsonValue> String(const FString& Value)
	{
		return MakeShared<FJsonValueString>(Value);
	}

	TSharedPtr<FJsonValue> Null()
	{
		return MakeShared<FJsonValueNull>();
	}

	TSharedPtr<FJsonValue> Vec2(const FPtVec2& Value)
	{
		TArray<TSharedPtr<FJsonValue>> Items;
		Items.Add(Number(Value.X));
		Items.Add(Number(Value.Y));
		return MakeShared<FJsonValueArray>(Items);
	}

	TSharedPtr<FJsonValue> Vec3(const PoolToolCore::PtVector& Value)
	{
		TArray<TSharedPtr<FJsonValue>> Items;
		Items.Add(Number(Value.X));
		Items.Add(Number(Value.Y));
		Items.Add(Number(Value.Z));
		return MakeShared<FJsonValueArray>(Items);
	}

	TSharedPtr<FJsonValue> Strings(const TArray<FString>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> Items;
		Items.Reserve(Values.Num());
		for (const FString& Value : Values)
		{
			Items.Add(String(Value));
		}
		return MakeShared<FJsonValueArray>(Items);
	}

	TSharedPtr<FJsonValue> Numbers(const TArray<double>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> Items;
		Items.Reserve(Values.Num());
		for (const double Value : Values)
		{
			Items.Add(Number(Value));
		}
		return MakeShared<FJsonValueArray>(Items);
	}

	TSharedPtr<FJsonValue> Vec2List(const TArray<FVector2D>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> Items;
		Items.Reserve(Values.Num());
		for (const FVector2D& Value : Values)
		{
			TArray<TSharedPtr<FJsonValue>> Pair;
			Pair.Add(Number(Value.X));
			Pair.Add(Number(Value.Y));
			Items.Add(MakeShared<FJsonValueArray>(Pair));
		}
		return MakeShared<FJsonValueArray>(Items);
	}

	TSharedPtr<FJsonValue> Rgb(const FPtRgb& Value)
	{
		TArray<TSharedPtr<FJsonValue>> Items;
		Items.Add(Number(Value.R));
		Items.Add(Number(Value.G));
		Items.Add(Number(Value.B));
		return MakeShared<FJsonValueArray>(Items);
	}

	TSharedPtr<FJsonValue> NumberMap(const TMap<FString, double>& Values)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		for (const TPair<FString, double>& Entry : Values)
		{
			Json->SetField(Entry.Key, Number(Entry.Value));
		}
		return MakeShared<FJsonValueObject>(Json);
	}

	TSharedPtr<FJsonValue> OptionalString(const TOptional<FString>& Value)
	{
		return Value.IsSet() ? String(Value.GetValue()) : Null();
	}
}
