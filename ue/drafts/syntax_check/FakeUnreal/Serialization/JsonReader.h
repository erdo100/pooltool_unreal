// STAND-IN, NOT UNREAL (see ../CoreMinimal.h): Unreal's JSON reader, as far as the
// drafts use it. The parsing itself is in JsonSerializer.h.

#pragma once

#include "CoreMinimal.h"

template <class CharType = TCHAR>
class TJsonReader
{
public:
	explicit TJsonReader(const FString& InText) : Text(InText) {}

	const FString& GetErrorMessage() const { return ErrorMessage; }

	FString Text;         // stand-in only
	FString ErrorMessage; // stand-in only
};

template <class CharType = TCHAR>
class TJsonReaderFactory
{
public:
	static TSharedRef<TJsonReader<CharType>> Create(const FString& JsonString)
	{
		return MakeShared<TJsonReader<CharType>>(JsonString);
	}
};
