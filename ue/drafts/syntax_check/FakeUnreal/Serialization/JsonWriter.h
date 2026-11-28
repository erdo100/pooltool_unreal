// STAND-IN, NOT UNREAL (see ../CoreMinimal.h): Unreal's JSON writer, as far as the
// drafts use it. The writing itself is in JsonSerializer.h.

#pragma once

#include "CoreMinimal.h"
#include "Policies/CondensedJsonPrintPolicy.h"

template <class CharType = TCHAR, class PrintPolicy = TCondensedJsonPrintPolicy<CharType>>
class TJsonWriter
{
public:
	explicit TJsonWriter(FString* InStream) : Stream(InStream) {}

	FString* Stream; // stand-in only
};

template <class CharType = TCHAR, class PrintPolicy = TCondensedJsonPrintPolicy<CharType>>
class TJsonWriterFactory
{
public:
	static TSharedRef<TJsonWriter<CharType, PrintPolicy>> Create(FString* const Stream, int32 InitialIndentLevel = 0)
	{
		(void)InitialIndentLevel;
		return MakeShared<TJsonWriter<CharType, PrintPolicy>>(Stream);
	}
};
