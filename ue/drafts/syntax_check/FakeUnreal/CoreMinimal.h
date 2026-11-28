// STAND-IN, NOT UNREAL. A minimal imitation of the parts of Unreal's Core API that the
// drafts in ue/drafts/PoolToolUE use, written from memory of UE 5.x so that the drafts
// can be compiled and smoke-tested before Unreal is installed (wave A). Passing against
// these headers proves the drafts are consistent C++, not that they compile in Unreal.
// Delete this folder once the drafts live in the Unreal project (wave B/C).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using int8 = std::int8_t;
using int16 = std::int16_t;
using int32 = std::int32_t;
using int64 = std::int64_t;
using uint8 = std::uint8_t;
using uint16 = std::uint16_t;
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
using TCHAR = wchar_t;
using ANSICHAR = char;

#define TEXT(Text) L##Text
#define INDEX_NONE (-1)
#define MIN_int32 ((int32)0x80000000)
#define MAX_int32 ((int32)0x7fffffff)

template <class T>
std::remove_reference_t<T>&& MoveTemp(T&& Value)
{
	return static_cast<std::remove_reference_t<T>&&>(Value);
}

// ---------------------------------------------------------------------------------
// FString

class FString
{
public:
	FString() = default;
	FString(const TCHAR* Text) : Data(Text ? Text : L"") {}
	FString(int32 Count, const TCHAR* Text) : Data(Text, static_cast<std::size_t>(Count)) {}

	const TCHAR* operator*() const { return Data.c_str(); }
	bool IsEmpty() const { return Data.empty(); }
	int32 Len() const { return static_cast<int32>(Data.size()); }
	void Reset() { Data.clear(); }

	FString& operator+=(const FString& Other)
	{
		Data += Other.Data;
		return *this;
	}
	friend FString operator+(const FString& A, const FString& B)
	{
		FString Result = A;
		Result += B;
		return Result;
	}
	bool operator==(const FString& Other) const { return Data == Other.Data; }
	bool operator!=(const FString& Other) const { return Data != Other.Data; }

	/** Like Unreal: the format must be a TCHAR literal, the arguments plain values or pointers. */
	template <std::size_t N, class... Types>
	static FString Printf(const TCHAR (&Format)[N], Types... Args)
	{
		static_assert(((std::is_arithmetic_v<Types> || std::is_pointer_v<Types> || std::is_enum_v<Types>) && ...),
			"Invalid argument(s) passed to FString::Printf");
		wchar_t Buffer[4096];
		const int Written = std::swprintf(Buffer, 4096, Format, Args...);
		return FString(Written < 0 ? L"(format error)" : Buffer);
	}

	/** Stand-in only. */
	const std::wstring& Std() const { return Data; }

private:
	std::wstring Data;
};

/** UTF-8 to TCHAR (stand-in for Unreal's conversion class). */
class FUTF8ToTCHAR
{
public:
	explicit FUTF8ToTCHAR(const ANSICHAR* Text)
	{
		const auto* Bytes = reinterpret_cast<const unsigned char*>(Text);
		while (*Bytes)
		{
			std::uint32_t CodePoint = *Bytes++;
			int Extra = CodePoint >= 0xF0 ? 3 : CodePoint >= 0xE0 ? 2 : CodePoint >= 0xC0 ? 1 : 0;
			CodePoint &= Extra == 3 ? 0x07u : Extra == 2 ? 0x0Fu : Extra == 1 ? 0x1Fu : 0x7Fu;
			while (Extra-- > 0 && *Bytes)
			{
				CodePoint = (CodePoint << 6) | (*Bytes++ & 0x3Fu);
			}
			if (CodePoint >= 0x10000)
			{
				CodePoint -= 0x10000;
				Buffer.push_back(static_cast<wchar_t>(0xD800 + (CodePoint >> 10)));
				Buffer.push_back(static_cast<wchar_t>(0xDC00 + (CodePoint & 0x3FF)));
			}
			else
			{
				Buffer.push_back(static_cast<wchar_t>(CodePoint));
			}
		}
	}
	const TCHAR* Get() const { return Buffer.c_str(); }
	int32 Length() const { return static_cast<int32>(Buffer.size()); }

private:
	std::wstring Buffer;
};

#define UTF8_TO_TCHAR(Text) (FUTF8ToTCHAR((const ANSICHAR*)(Text)).Get())

// ---------------------------------------------------------------------------------
// Containers

template <class T>
class TArray
{
public:
	TArray() = default;
	TArray(std::initializer_list<T> Items) : Data(Items) {}

	int32 Num() const { return static_cast<int32>(Data.size()); }
	T* GetData() { return Data.data(); }
	const T* GetData() const { return Data.data(); }
	T& operator[](int32 Index) { return Data[static_cast<std::size_t>(Index)]; }
	const T& operator[](int32 Index) const { return Data[static_cast<std::size_t>(Index)]; }
	bool IsValidIndex(int32 Index) const { return Index >= 0 && Index < Num(); }

	int32 Add(const T& Item)
	{
		Data.push_back(Item);
		return Num() - 1;
	}
	int32 Add(T&& Item)
	{
		Data.push_back(std::move(Item));
		return Num() - 1;
	}
	template <class... Args>
	int32 Emplace(Args&&... Arguments)
	{
		Data.emplace_back(std::forward<Args>(Arguments)...);
		return Num() - 1;
	}
	void Reserve(int32 Count) { Data.reserve(static_cast<std::size_t>(Count)); }
	void Reset() { Data.clear(); }
	void Empty() { Data.clear(); }
	void SetNum(int32 Count) { Data.resize(static_cast<std::size_t>(Count)); }
	void SetNumUninitialized(int32 Count) { Data.resize(static_cast<std::size_t>(Count)); }

	template <class K>
	int32 IndexOfByKey(const K& Key) const
	{
		for (int32 Index = 0; Index < Num(); ++Index)
		{
			if (Data[static_cast<std::size_t>(Index)] == Key)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	bool operator==(const TArray& Other) const { return Data == Other.Data; }

	auto begin() { return Data.begin(); }
	auto end() { return Data.end(); }
	auto begin() const { return Data.begin(); }
	auto end() const { return Data.end(); }

private:
	std::vector<T> Data;
};

template <class T>
class TArrayView
{
public:
	TArrayView() = default;
	TArrayView(T* InData, int32 InNum) : Pointer(InData), Count(InNum) {}
	template <class U>
	TArrayView(const TArray<U>& Array) : Pointer(Array.GetData()), Count(Array.Num()) {}
	template <class U>
	TArrayView(TArray<U>& Array) : Pointer(Array.GetData()), Count(Array.Num()) {}

	T* GetData() const { return Pointer; }
	int32 Num() const { return Count; }

private:
	T* Pointer = nullptr;
	int32 Count = 0;
};

template <class T>
using TConstArrayView = TArrayView<const T>;

template <class K, class V>
struct TPair
{
	K Key;
	V Value;
	bool operator==(const TPair& Other) const { return Key == Other.Key && Value == Other.Value; }
};

/** Insertion-ordered, as Unreal's TMap is without removals. */
template <class K, class V>
class TMap
{
public:
	V& Add(const K& Key, const V& Value)
	{
		if (V* Existing = Find(Key))
		{
			*Existing = Value;
			return *Existing;
		}
		Data.push_back(TPair<K, V>{Key, Value});
		return Data.back().Value;
	}
	V* Find(const K& Key)
	{
		for (TPair<K, V>& Pair : Data)
		{
			if (Pair.Key == Key)
			{
				return &Pair.Value;
			}
		}
		return nullptr;
	}
	const V* Find(const K& Key) const { return const_cast<TMap*>(this)->Find(Key); }
	int32 Num() const { return static_cast<int32>(Data.size()); }
	bool operator==(const TMap& Other) const { return Data == Other.Data; }

	auto begin() { return Data.begin(); }
	auto end() { return Data.end(); }
	auto begin() const { return Data.begin(); }
	auto end() const { return Data.end(); }

private:
	std::vector<TPair<K, V>> Data;
};

template <class T>
class TOptional
{
public:
	TOptional() = default;
	TOptional(const T& Value) : Data(Value) {}
	TOptional(T&& Value) : Data(std::move(Value)) {}
	TOptional& operator=(const T& Value)
	{
		Data = Value;
		return *this;
	}
	TOptional& operator=(T&& Value)
	{
		Data = std::move(Value);
		return *this;
	}
	bool IsSet() const { return Data.has_value(); }
	const T& GetValue() const { return *Data; }
	T& GetValue() { return *Data; }
	void Reset() { Data.reset(); }
	template <class... Args>
	T& Emplace(Args&&... Arguments)
	{
		return Data.emplace(std::forward<Args>(Arguments)...);
	}
	bool operator==(const TOptional& Other) const { return Data == Other.Data; }

private:
	std::optional<T> Data;
};

// ---------------------------------------------------------------------------------
// Shared pointers

template <class T>
class TSharedRef;

template <class T>
class TSharedPtr
{
public:
	TSharedPtr() = default;
	TSharedPtr(std::nullptr_t) {}
	template <class U>
	TSharedPtr(const TSharedPtr<U>& Other) : Pointer(Other.Pointer) {}
	template <class U>
	TSharedPtr(const TSharedRef<U>& Other) : Pointer(Other.Pointer) {}

	bool IsValid() const { return static_cast<bool>(Pointer); }
	T* Get() const { return Pointer.get(); }
	T* operator->() const { return Pointer.get(); }
	T& operator*() const { return *Pointer; }
	TSharedRef<T> ToSharedRef() const { return TSharedRef<T>(Pointer); }

	std::shared_ptr<T> Pointer; // stand-in only
};

template <class T>
class TSharedRef
{
public:
	explicit TSharedRef(std::shared_ptr<T> InPointer) : Pointer(std::move(InPointer)) {}
	template <class U>
	TSharedRef(const TSharedRef<U>& Other) : Pointer(Other.Pointer) {}

	T* operator->() const { return Pointer.get(); }
	T& operator*() const { return *Pointer; }

	std::shared_ptr<T> Pointer; // stand-in only
};

template <class T, class... Args>
TSharedRef<T> MakeShared(Args&&... Arguments)
{
	return TSharedRef<T>(std::make_shared<T>(std::forward<Args>(Arguments)...));
}

// ---------------------------------------------------------------------------------
// Math and memory

struct FVector
{
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;
	FVector() = default;
	FVector(double InX, double InY, double InZ) : X(InX), Y(InY), Z(InZ) {}
	static const FVector ZeroVector;
};
inline const FVector FVector::ZeroVector(0.0, 0.0, 0.0);

struct FQuat
{
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;
	double W = 1.0;
	FQuat() = default;
	FQuat(double InX, double InY, double InZ, double InW) : X(InX), Y(InY), Z(InZ), W(InW) {}
	/** Unreal: the right operand is applied first. */
	FQuat operator*(const FQuat& Q) const
	{
		return FQuat(W * Q.X + X * Q.W + Y * Q.Z - Z * Q.Y, W * Q.Y - X * Q.Z + Y * Q.W + Z * Q.X,
			W * Q.Z + X * Q.Y - Y * Q.X + Z * Q.W, W * Q.W - X * Q.X - Y * Q.Y - Z * Q.Z);
	}
	static const FQuat Identity;
};
inline const FQuat FQuat::Identity(0.0, 0.0, 0.0, 1.0);

/** In memory B, G, R, A, as Unreal's FColor on little-endian platforms. */
struct FColor
{
	uint8 B = 0;
	uint8 G = 0;
	uint8 R = 0;
	uint8 A = 0;
	FColor() = default;
	FColor(uint8 InR, uint8 InG, uint8 InB, uint8 InA = 255) : B(InB), G(InG), R(InR), A(InA) {}
};

struct FMath
{
	static bool IsFinite(double Value) { return std::isfinite(Value); }
	static double FloorToDouble(double Value) { return std::floor(Value); }
};

struct FMemory
{
	static void* Memcpy(void* Destination, const void* Source, std::size_t Count)
	{
		return std::memcpy(Destination, Source, Count);
	}
};
