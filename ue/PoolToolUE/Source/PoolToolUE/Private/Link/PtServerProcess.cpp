// Owner: C1 (link).

#include "Link/PtServerProcess.h"

#include "Core/PtLog.h"
#include "Core/PtProtocol.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Packaging/PtRuntimePaths.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
// TRUE, FALSE and the other Windows types for the process API (hidden again at the end).
#include "Windows/AllowWindowsPlatformTypes.h"
#endif

namespace PtServerProcessDetail
{
	/** Lines of output kept for error messages. */
	constexpr int32 TailLines = 20;

	/** A path as one command-line argument: forward slashes (Python takes them), no trailing slash, quoted. */
	FString QuotePath(const FString& Path)
	{
		FString Normalized = Path;
		FPaths::NormalizeFilename(Normalized);
		while (Normalized.Len() > 3 && Normalized.EndsWith(TEXT("/")))
		{
			Normalized.LeftChopInline(1);
		}
		return FString::Printf(TEXT("\"%s\""), *Normalized);
	}

	FString PlatformPath(const FString& Path)
	{
		FString Result = FPaths::ConvertRelativePathToFull(Path);
		FPaths::MakePlatformFilename(Result);
		return Result;
	}

#if PLATFORM_WINDOWS
	/**
	 * One job object for every server this process starts: it kills them when this Unreal
	 * process ends, however it ends. Never closed (the system closes it at exit).
	 */
	HANDLE ServerJob()
	{
		static HANDLE Job = []() -> HANDLE
		{
			HANDLE NewJob = ::CreateJobObjectW(nullptr, nullptr);
			if (NewJob == nullptr)
			{
				return nullptr;
			}
			JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = {};
			Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
			if (!::SetInformationJobObject(NewJob, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)))
			{
				::CloseHandle(NewJob);
				return nullptr;
			}
			return NewJob;
		}();
		return Job;
	}

	FString LastErrorText()
	{
		const uint32 Code = ::GetLastError();
		TCHAR Text[512] = {};
		FPlatformMisc::GetSystemErrorMessage(Text, UE_ARRAY_COUNT(Text), Code);
		return FString::Printf(TEXT("%s (0x%08x)"), Text, Code);
	}

	/**
	 * This process's environment with Overrides applied (an unset value removes the
	 * variable), as a block for CreateProcessW: "Name=Value\0...\0\0", sorted by name.
	 * The variables of this process stay as they are.
	 */
	TArray<TCHAR> EnvironmentBlock(const TMap<FString, TOptional<FString>>& Overrides)
	{
		// FString keys compare without case, as Windows does for variable names.
		TMap<FString, FString> Variables;
		TArray<FString> Hidden; // "=C:=C:\..." entries: kept as they are, first
		if (LPWCH Strings = ::GetEnvironmentStringsW())
		{
			for (const TCHAR* Entry = Strings; *Entry != TEXT('\0'); Entry += FCString::Strlen(Entry) + 1)
			{
				const FString Text(Entry);
				const int32 Equals = Text.Find(TEXT("="), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1);
				if (Text.StartsWith(TEXT("=")))
				{
					Hidden.Add(Text);
				}
				else if (Equals != INDEX_NONE)
				{
					Variables.Add(Text.Left(Equals), Text.Mid(Equals + 1));
				}
			}
			::FreeEnvironmentStringsW(Strings);
		}
		for (const TPair<FString, TOptional<FString>>& Override : Overrides)
		{
			Variables.Remove(Override.Key);
			if (Override.Value.IsSet())
			{
				Variables.Add(Override.Key, Override.Value.GetValue());
			}
		}
		Variables.KeySort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::IgnoreCase) < 0; });
		TArray<TCHAR> Block;
		auto Append = [&Block](const FString& Entry)
		{
			Block.Append(*Entry, Entry.Len());
			Block.Add(TEXT('\0'));
		};
		for (const FString& Entry : Hidden)
		{
			Append(Entry);
		}
		for (const TPair<FString, FString>& Variable : Variables)
		{
			Append(Variable.Key + TEXT("=") + Variable.Value);
		}
		Block.Add(TEXT('\0'));
		return Block;
	}
#endif
}

// ---------------------------------------------------------------------------------
// FPtServerLaunch

FPtServerLaunch FPtServerLaunch::FromRuntimePaths()
{
	FPtServerLaunch Launch;
	Launch.Python = PtRuntimePaths::PythonExecutable();
	Launch.WorkingDirectory = PtRuntimePaths::ServerWorkingDirectory();
	Launch.Environment = PtRuntimePaths::ServerEnvironment();
	Launch.NumbaCacheDir = PtRuntimePaths::NumbaCacheDir();
	Launch.SessionDir = PtRuntimePaths::SessionDir();
	Launch.LogFile = PtRuntimePaths::ServerLogFile();
	return Launch;
}

FString FPtServerLaunch::BuildArguments() const
{
	using namespace PtServerProcessDetail;
	FString Arguments = TEXT("-m ptserver --once");
	if (!LogFile.IsEmpty())
	{
		Arguments += TEXT(" --log-file ") + QuotePath(LogFile);
	}
	if (!NumbaCacheDir.IsEmpty())
	{
		Arguments += TEXT(" --numba-cache-dir ") + QuotePath(NumbaCacheDir);
	}
	if (SessionDir.IsSet())
	{
		Arguments += TEXT(" --session-dir ") + (SessionDir->IsEmpty() ? FString(TEXT("\"\"")) : QuotePath(SessionDir.GetValue()));
	}
	if (!bWarmup)
	{
		Arguments += TEXT(" --no-warmup");
	}
	return Arguments;
}

// ---------------------------------------------------------------------------------
// FPtServerProcess

FPtServerProcess::~FPtServerProcess()
{
	if (Handle.IsValid())
	{
		if (FPlatformProcess::IsProcRunning(Handle))
		{
			Kill();
		}
		FPlatformProcess::CloseProc(Handle);
	}
	ClosePipes();
}

void FPtServerProcess::ClosePipes()
{
	for (void** Pipe : {&StdoutRead, &StdoutWrite, &StderrRead, &StderrWrite})
	{
		if (*Pipe != nullptr)
		{
			FPlatformProcess::ClosePipe(*Pipe, nullptr);
			*Pipe = nullptr;
		}
	}
}

bool FPtServerProcess::Start(const FPtServerLaunch& Launch, FString& OutError)
{
	using namespace PtServerProcessDetail;
	check(!Handle.IsValid());
	if (Launch.Python.IsEmpty() || !FPaths::FileExists(Launch.Python))
	{
		OutError = FString::Printf(TEXT("no Python at '%s': pass -PtPython=<python.exe> (or -PtMock to run without the server)"), *Launch.Python);
		return false;
	}
	if (!Launch.LogFile.IsEmpty())
	{
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Launch.LogFile), true);
	}
	// The child writes to these ends; this process reads the others without blocking.
	if (!FPlatformProcess::CreatePipe(StdoutRead, StdoutWrite) || !FPlatformProcess::CreatePipe(StderrRead, StderrWrite))
	{
		ClosePipes();
		OutError = TEXT("cannot create the pipes for the server's output");
		return false;
	}

	TMap<FString, TOptional<FString>> Overrides;
	for (const TPair<FString, FString>& Variable : Launch.Environment)
	{
		Overrides.Add(Variable.Key, Variable.Value);
	}
	if (!Overrides.Contains(TEXT("PYTHONHOME")))
	{
		Overrides.Add(TEXT("PYTHONHOME"), TOptional<FString>()); // the venv's Python finds its own home
	}
	const FString Python = PlatformPath(Launch.Python);
	const FString WorkingDirectory = Launch.WorkingDirectory.IsEmpty() ? FString() : PlatformPath(Launch.WorkingDirectory);
	const FString Arguments = Launch.ArgumentsOverride.IsSet() ? Launch.ArgumentsOverride.GetValue() : Launch.BuildArguments();

#if PLATFORM_WINDOWS
	// CreateProcessW itself rather than FPlatformProcess::CreateProc: the process starts
	// suspended so that it joins the job before it can start a child (a venv's python.exe
	// is a launcher that starts the real interpreter), and it gets its own environment
	// block instead of a temporary change of this process's variables.
	TArray<TCHAR> Environment = EnvironmentBlock(Overrides);
	HANDLE Inherited[2] = {static_cast<HANDLE>(StdoutWrite), static_cast<HANDLE>(StderrWrite)};
	SIZE_T AttributeSize = 0;
	::InitializeProcThreadAttributeList(nullptr, 1, 0, &AttributeSize);
	TArray<uint8> AttributeBuffer;
	AttributeBuffer.SetNumZeroed(static_cast<int32>(AttributeSize));
	LPPROC_THREAD_ATTRIBUTE_LIST Attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(AttributeBuffer.GetData());
	if (!::InitializeProcThreadAttributeList(Attributes, 1, 0, &AttributeSize) ||
		!::UpdateProcThreadAttribute(Attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, Inherited, sizeof(Inherited), nullptr, nullptr))
	{
		OutError = FString::Printf(TEXT("cannot prepare the server process: %s"), *LastErrorText());
		ClosePipes();
		return false;
	}
	STARTUPINFOEXW StartupInfo = {};
	StartupInfo.StartupInfo.cb = sizeof(StartupInfo);
	StartupInfo.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	StartupInfo.StartupInfo.wShowWindow = SW_HIDE;
	StartupInfo.StartupInfo.hStdInput = nullptr;
	StartupInfo.StartupInfo.hStdOutput = static_cast<HANDLE>(StdoutWrite);
	StartupInfo.StartupInfo.hStdError = static_cast<HANDLE>(StderrWrite);
	StartupInfo.lpAttributeList = Attributes;
	FString CommandLine = FString::Printf(TEXT("\"%s\" %s"), *Python, *Arguments);
	PROCESS_INFORMATION Info = {};
	const DWORD Flags = CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT;
	const BOOL bCreated = ::CreateProcessW(nullptr, CommandLine.GetCharArray().GetData(), nullptr, nullptr, TRUE, Flags, Environment.GetData(),
		WorkingDirectory.IsEmpty() ? nullptr : *WorkingDirectory, &StartupInfo.StartupInfo, &Info);
	const FString CreateError = bCreated ? FString() : LastErrorText();
	::DeleteProcThreadAttributeList(Attributes);
	// The child has its copies of the write ends now.
	FPlatformProcess::ClosePipe(nullptr, StdoutWrite);
	FPlatformProcess::ClosePipe(nullptr, StderrWrite);
	StdoutWrite = nullptr;
	StderrWrite = nullptr;
	if (!bCreated)
	{
		OutError = FString::Printf(TEXT("cannot start '%s': %s"), *Python, *CreateError);
		ClosePipes();
		return false;
	}
	if (HANDLE Job = ServerJob())
	{
		if (!::AssignProcessToJobObject(Job, Info.hProcess))
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Link] the server is not in the job object (%s); it may outlive a crashed game"), *LastErrorText());
		}
	}
	::ResumeThread(Info.hThread);
	::CloseHandle(Info.hThread);
	Handle = FProcHandle(Info.hProcess);
	ProcessId = Info.dwProcessId;
#else
	// Other platforms: the engine's CreateProc with the variables set around the call.
	TArray<TPair<FString, FString>> Saved;
	for (const TPair<FString, TOptional<FString>>& Override : Overrides)
	{
		Saved.Emplace(Override.Key, FPlatformMisc::GetEnvironmentVariable(*Override.Key));
		FPlatformMisc::SetEnvironmentVar(*Override.Key, Override.Value.IsSet() ? *Override.Value.GetValue() : TEXT(""));
	}
	Handle = FPlatformProcess::CreateProc(*Python, *Arguments, true, true, true, &ProcessId, 0,
		WorkingDirectory.IsEmpty() ? nullptr : *WorkingDirectory, StdoutWrite, nullptr, StderrWrite);
	for (const TPair<FString, FString>& Variable : Saved)
	{
		FPlatformMisc::SetEnvironmentVar(*Variable.Key, *Variable.Value);
	}
	if (!Handle.IsValid())
	{
		OutError = FString::Printf(TEXT("cannot start '%s'"), *Python);
		ClosePipes();
		return false;
	}
#endif
	UE_LOG(LogPoolTool, Log, TEXT("[Link] started ptserver, pid %u: \"%s\" %s (in %s)"), ProcessId, *Python, *Arguments, *WorkingDirectory);
	return true;
}

TOptional<int32> FPtServerProcess::ParsePortLine(const FString& Line)
{
	const FString Trimmed = Line.TrimStartAndEnd();
	if (!Trimmed.StartsWith(PtProtocol::PortLinePrefix, ESearchCase::CaseSensitive))
	{
		return {};
	}
	const FString Number = Trimmed.Mid(FCString::Strlen(PtProtocol::PortLinePrefix));
	if (Number.IsEmpty() || Number.Len() > 5)
	{
		return {};
	}
	for (const TCHAR Char : Number)
	{
		if (!FChar::IsDigit(Char))
		{
			return {};
		}
	}
	const int32 Port = FCString::Atoi(*Number);
	if (Port < 1 || Port > 65535)
	{
		return {};
	}
	return Port;
}

void FPtServerProcess::TakeLines(TArray<uint8>& Buffer, TArray<FString>& OutLines)
{
	int32 Start = 0;
	for (int32 Index = 0; Index < Buffer.Num(); ++Index)
	{
		if (Buffer[Index] != '\n')
		{
			continue;
		}
		int32 End = Index;
		if (End > Start && Buffer[End - 1] == '\r')
		{
			--End;
		}
		const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Buffer.GetData() + Start), End - Start);
		OutLines.Emplace(Converted.Length(), Converted.Get());
		Start = Index + 1;
	}
	if (Start > 0)
	{
		Buffer.RemoveAt(0, Start, EAllowShrinking::No);
	}
}

void FPtServerProcess::NoteOutput(const FString& Line)
{
	if (Line.TrimStartAndEnd().IsEmpty())
	{
		return;
	}
	Tail.Add(Line);
	if (Tail.Num() > PtServerProcessDetail::TailLines)
	{
		Tail.RemoveAt(0);
	}
}

void FPtServerProcess::Drain()
{
	TArray<uint8> Bytes;
	if (StdoutRead != nullptr && FPlatformProcess::ReadPipeToArray(StdoutRead, Bytes))
	{
		StdoutBuffer.Append(Bytes);
	}
	Bytes.Reset();
	if (StderrRead != nullptr && FPlatformProcess::ReadPipeToArray(StderrRead, Bytes))
	{
		StderrBuffer.Append(Bytes);
	}
	TArray<FString> Lines;
	TakeLines(StdoutBuffer, Lines);
	for (const FString& Line : Lines)
	{
		if (!Port.IsSet())
		{
			if (const TOptional<int32> Parsed = ParsePortLine(Line))
			{
				Port = Parsed;
				continue;
			}
		}
		// The contract allows only the port line on stdout; anything else is worth seeing.
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] ptserver stdout: %s"), *Line);
		NoteOutput(Line);
	}
	Lines.Reset();
	TakeLines(StderrBuffer, Lines);
	for (const FString& Line : Lines)
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Link] ptserver: %s"), *Line);
		NoteOutput(Line);
	}
}

TOptional<int32> FPtServerProcess::PollPort()
{
	Drain();
	return Port;
}

bool FPtServerProcess::IsRunning()
{
	return Handle.IsValid() && FPlatformProcess::IsProcRunning(Handle);
}

TOptional<int32> FPtServerProcess::GetExitCode()
{
	if (!ExitCode.IsSet() && Handle.IsValid() && !FPlatformProcess::IsProcRunning(Handle))
	{
		int32 Code = 0;
		if (FPlatformProcess::GetProcReturnCode(Handle, &Code))
		{
			ExitCode = Code;
		}
	}
	return ExitCode;
}

FString FPtServerProcess::GetOutputTail() const
{
	return FString::Join(Tail, TEXT(" | "));
}

void FPtServerProcess::Stop(double GraceSeconds)
{
	const double Deadline = FPlatformTime::Seconds() + GraceSeconds;
	while (IsRunning() && FPlatformTime::Seconds() < Deadline)
	{
		Drain();
		FPlatformProcess::Sleep(0.02f);
	}
	if (IsRunning())
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Link] ptserver (pid %u) still runs after %.1f s; killing it"), ProcessId, GraceSeconds);
		Kill();
	}
	Drain();
	GetExitCode();
}

void FPtServerProcess::Kill()
{
	if (!IsRunning())
	{
		return;
	}
	FPlatformProcess::TerminateProc(Handle, true);
	const double Deadline = FPlatformTime::Seconds() + 5.0;
	while (IsRunning() && FPlatformTime::Seconds() < Deadline)
	{
		FPlatformProcess::Sleep(0.01f);
	}
	Drain();
	GetExitCode();
}

#if PLATFORM_WINDOWS
#include "Windows/HideWindowsPlatformTypes.h"
#endif
