// STAND-IN, NOT UNREAL (see ../CoreMinimal.h): FJsonSerializer with a small JSON
// parser and a condensed writer, enough for the drafts' smoke test. Numbers are
// written with %.17g, which is what Unreal's TJsonWriter is believed to do; that is
// exactly the point the drafts flag as untested (PtJson::Integer).

#pragma once

#include <cwctype>

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"

class FJsonSerializer
{
public:
	template <class CharType>
	static bool Deserialize(const TSharedRef<TJsonReader<CharType>>& Reader, TSharedPtr<FJsonValue>& OutValue)
	{
		const std::wstring& Text = Reader->Text.Std();
		std::size_t At = 0;
		std::wstring Error;
		OutValue = ParseValue(Text, At, Error);
		SkipSpace(Text, At);
		if (Error.empty() && At != Text.size())
		{
			Error = L"trailing characters";
		}
		if (!Error.empty())
		{
			Reader->ErrorMessage = FString(Error.c_str());
			OutValue = nullptr;
			return false;
		}
		return true;
	}

	template <class CharType, class PrintPolicy>
	static bool Serialize(const TSharedRef<FJsonObject>& Object, const TSharedRef<TJsonWriter<CharType, PrintPolicy>>& Writer)
	{
		std::wstring Out;
		WriteObject(*Object, Out);
		*Writer->Stream = FString(Out.c_str());
		return true;
	}

private:
	static void SkipSpace(const std::wstring& Text, std::size_t& At)
	{
		while (At < Text.size() && (Text[At] == L' ' || Text[At] == L'\t' || Text[At] == L'\n' || Text[At] == L'\r'))
		{
			++At;
		}
	}

	static bool Literal(const std::wstring& Text, std::size_t& At, const wchar_t* Word)
	{
		const std::size_t Length = std::wcslen(Word);
		if (Text.compare(At, Length, Word) == 0)
		{
			At += Length;
			return true;
		}
		return false;
	}

	static TSharedPtr<FJsonValue> ParseValue(const std::wstring& Text, std::size_t& At, std::wstring& Error)
	{
		SkipSpace(Text, At);
		if (At >= Text.size())
		{
			Error = L"unexpected end";
			return nullptr;
		}
		const wchar_t Next = Text[At];
		if (Next == L'{')
		{
			++At;
			TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			SkipSpace(Text, At);
			if (At < Text.size() && Text[At] == L'}')
			{
				++At;
				return MakeShared<FJsonValueObject>(Object);
			}
			while (Error.empty())
			{
				SkipSpace(Text, At);
				std::wstring Key;
				if (!ParseString(Text, At, Key, Error))
				{
					break;
				}
				SkipSpace(Text, At);
				if (At >= Text.size() || Text[At] != L':')
				{
					Error = L"expected ':'";
					break;
				}
				++At;
				TSharedPtr<FJsonValue> Value = ParseValue(Text, At, Error);
				if (!Error.empty())
				{
					break;
				}
				Object->SetField(FString(Key.c_str()), Value);
				SkipSpace(Text, At);
				if (At < Text.size() && Text[At] == L',')
				{
					++At;
					continue;
				}
				if (At < Text.size() && Text[At] == L'}')
				{
					++At;
					return MakeShared<FJsonValueObject>(Object);
				}
				Error = L"expected ',' or '}'";
			}
			return nullptr;
		}
		if (Next == L'[')
		{
			++At;
			TArray<TSharedPtr<FJsonValue>> Items;
			SkipSpace(Text, At);
			if (At < Text.size() && Text[At] == L']')
			{
				++At;
				return MakeShared<FJsonValueArray>(Items);
			}
			while (Error.empty())
			{
				Items.Add(ParseValue(Text, At, Error));
				if (!Error.empty())
				{
					break;
				}
				SkipSpace(Text, At);
				if (At < Text.size() && Text[At] == L',')
				{
					++At;
					continue;
				}
				if (At < Text.size() && Text[At] == L']')
				{
					++At;
					return MakeShared<FJsonValueArray>(Items);
				}
				Error = L"expected ',' or ']'";
			}
			return nullptr;
		}
		if (Next == L'"')
		{
			std::wstring Value;
			if (!ParseString(Text, At, Value, Error))
			{
				return nullptr;
			}
			return MakeShared<FJsonValueString>(FString(Value.c_str()));
		}
		if (Literal(Text, At, L"true"))
		{
			return MakeShared<FJsonValueBoolean>(true);
		}
		if (Literal(Text, At, L"false"))
		{
			return MakeShared<FJsonValueBoolean>(false);
		}
		if (Literal(Text, At, L"null"))
		{
			return MakeShared<FJsonValueNull>();
		}
		if (Next == L'-' || (Next >= L'0' && Next <= L'9'))
		{
			const wchar_t* Start = Text.c_str() + At;
			wchar_t* End = nullptr;
			const double Number = std::wcstod(Start, &End);
			At += static_cast<std::size_t>(End - Start);
			return MakeShared<FJsonValueNumber>(Number);
		}
		Error = L"unexpected character";
		return nullptr;
	}

	static bool ParseString(const std::wstring& Text, std::size_t& At, std::wstring& Out, std::wstring& Error)
	{
		if (At >= Text.size() || Text[At] != L'"')
		{
			Error = L"expected a string";
			return false;
		}
		++At;
		while (At < Text.size() && Text[At] != L'"')
		{
			wchar_t Character = Text[At++];
			if (Character == L'\\' && At < Text.size())
			{
				const wchar_t Escape = Text[At++];
				switch (Escape)
				{
				case L'n': Character = L'\n'; break;
				case L't': Character = L'\t'; break;
				case L'r': Character = L'\r'; break;
				case L'b': Character = L'\b'; break;
				case L'f': Character = L'\f'; break;
				case L'u':
					Character = static_cast<wchar_t>(std::wcstoul(Text.substr(At, 4).c_str(), nullptr, 16));
					At += 4;
					break;
				default: Character = Escape; break;
				}
			}
			Out.push_back(Character);
		}
		if (At >= Text.size())
		{
			Error = L"unterminated string";
			return false;
		}
		++At;
		return true;
	}

	static void WriteString(const std::wstring& Value, std::wstring& Out)
	{
		Out.push_back(L'"');
		for (const wchar_t Character : Value)
		{
			switch (Character)
			{
			case L'"': Out += L"\\\""; break;
			case L'\\': Out += L"\\\\"; break;
			case L'\n': Out += L"\\n"; break;
			case L'\r': Out += L"\\r"; break;
			case L'\t': Out += L"\\t"; break;
			default:
				if (Character < 0x20)
				{
					wchar_t Buffer[8];
					std::swprintf(Buffer, 8, L"\\u%04x", static_cast<unsigned>(Character));
					Out += Buffer;
				}
				else
				{
					Out.push_back(Character);
				}
			}
		}
		Out.push_back(L'"');
	}

	static void WriteValue(const TSharedPtr<FJsonValue>& Value, std::wstring& Out)
	{
		if (!Value.IsValid())
		{
			Out += L"null";
			return;
		}
		switch (Value->Type)
		{
		case EJson::Number:
		{
			wchar_t Buffer[64];
			std::swprintf(Buffer, 64, L"%.17g", Value->AsNumber());
			Out += Buffer;
			break;
		}
		case EJson::String: WriteString(Value->AsString().Std(), Out); break;
		case EJson::Boolean: Out += Value->AsBool() ? L"true" : L"false"; break;
		case EJson::Array:
		{
			Out.push_back(L'[');
			bool bFirst = true;
			for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
			{
				if (!bFirst)
				{
					Out.push_back(L',');
				}
				bFirst = false;
				WriteValue(Item, Out);
			}
			Out.push_back(L']');
			break;
		}
		case EJson::Object: WriteObject(*Value->AsObject(), Out); break;
		default: Out += L"null"; break;
		}
	}

	static void WriteObject(const FJsonObject& Object, std::wstring& Out)
	{
		Out.push_back(L'{');
		bool bFirst = true;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Object.Values)
		{
			if (!bFirst)
			{
				Out.push_back(L',');
			}
			bFirst = false;
			WriteString(Entry.Key.Std(), Out);
			Out.push_back(L':');
			WriteValue(Entry.Value, Out);
		}
		Out.push_back(L'}');
	}
};
