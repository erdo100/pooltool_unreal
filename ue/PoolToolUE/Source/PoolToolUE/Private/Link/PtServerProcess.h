// Owner: C1 (link). The game-mode ptserver process: `python -m ptserver --once ...`.
//
// stdout carries only the PTSERVER_PORT= line (CONTRACT.md 2); stderr gets what Python
// writes before the server's --log-file takes over (an import error, a bad argument).
// Both are pipes the link drains on every tick, so neither can fill up and stop the
// server; stderr lines are logged. The process gets no window (CREATE_NO_WINDOW), and on
// Windows it joins a job object that kills it when this Unreal process ends, so no server
// outlives a crashed game even before it had its first client (--once only covers the
// time after).

#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformProcess.h"
#include "Link/PtLinkTransport.h"

class FPtServerProcess : public IPtServerProcess
{
public:
	virtual ~FPtServerProcess() override;

	// IPtServerProcess
	virtual bool Start(const FPtServerLaunch& Launch, FString& OutError) override;
	virtual TOptional<int32> PollPort() override;
	virtual bool IsRunning() override;
	virtual TOptional<int32> GetExitCode() override;
	virtual FString GetOutputTail() const override;
	virtual uint32 GetProcessId() const override { return ProcessId; }
	virtual void Stop(double GraceSeconds) override;
	virtual void Kill() override;

	/** Parse "PTSERVER_PORT=<n>"; unset for any other line. */
	static TOptional<int32> ParsePortLine(const FString& Line);

private:
	/** Move complete lines out of Buffer (UTF-8, \n or \r\n). */
	static void TakeLines(TArray<uint8>& Buffer, TArray<FString>& OutLines);
	void Drain();
	void NoteOutput(const FString& Line);
	void ClosePipes();

	FProcHandle Handle;
	uint32 ProcessId = 0;
	void* StdoutRead = nullptr;
	void* StdoutWrite = nullptr;
	void* StderrRead = nullptr;
	void* StderrWrite = nullptr;
	TArray<uint8> StdoutBuffer;
	TArray<uint8> StderrBuffer;
	TOptional<int32> Port;
	TOptional<int32> ExitCode;
	/** The last lines written besides the port line. */
	TArray<FString> Tail;
};
