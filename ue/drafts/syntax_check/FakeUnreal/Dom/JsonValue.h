// STAND-IN, NOT UNREAL (see ../CoreMinimal.h): the parts of Unreal's FJsonValue the
// drafts use.

#pragma once

#include "CoreMinimal.h"

enum class EJson
{
	None,
	Null,
	String,
	Number,
	Boolean,
	Array,
	Object
};

class FJsonObject;

class FJsonValue
{
public:
	virtual ~FJsonValue() = default;

	EJson Type = EJson::None;

	// Unreal converts between types here (and logs); the drafts check Type first.
	virtual double AsNumber() const { return 0.0; }
	virtual FString AsString() const { return FString(); }
	virtual bool AsBool() const { return false; }
	virtual const TArray<TSharedPtr<FJsonValue>>& AsArray() const
	{
		static const TArray<TSharedPtr<FJsonValue>> Empty;
		return Empty;
	}
	virtual const TSharedPtr<FJsonObject>& AsObject() const
	{
		static const TSharedPtr<FJsonObject> Empty;
		return Empty;
	}
	bool IsNull() const { return Type == EJson::Null || Type == EJson::None; }
};

class FJsonValueNumber : public FJsonValue
{
public:
	explicit FJsonValueNumber(double InValue) : Value(InValue) { Type = EJson::Number; }
	double AsNumber() const override { return Value; }

private:
	double Value;
};

class FJsonValueString : public FJsonValue
{
public:
	explicit FJsonValueString(const FString& InValue) : Value(InValue) { Type = EJson::String; }
	FString AsString() const override { return Value; }

private:
	FString Value;
};

class FJsonValueBoolean : public FJsonValue
{
public:
	explicit FJsonValueBoolean(bool bInValue) : bValue(bInValue) { Type = EJson::Boolean; }
	bool AsBool() const override { return bValue; }

private:
	bool bValue;
};

class FJsonValueArray : public FJsonValue
{
public:
	explicit FJsonValueArray(const TArray<TSharedPtr<FJsonValue>>& InValue) : Value(InValue) { Type = EJson::Array; }
	const TArray<TSharedPtr<FJsonValue>>& AsArray() const override { return Value; }

private:
	TArray<TSharedPtr<FJsonValue>> Value;
};

class FJsonValueObject : public FJsonValue
{
public:
	explicit FJsonValueObject(TSharedPtr<FJsonObject> InValue) : Value(InValue) { Type = EJson::Object; }
	const TSharedPtr<FJsonObject>& AsObject() const override { return Value; }

private:
	TSharedPtr<FJsonObject> Value;
};

class FJsonValueNull : public FJsonValue
{
public:
	FJsonValueNull() { Type = EJson::Null; }
};
