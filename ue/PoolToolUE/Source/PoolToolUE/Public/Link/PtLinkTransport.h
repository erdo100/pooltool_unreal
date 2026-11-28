// Owner: C1 (link). The two seams of the WebSocket link, so that its protocol logic is
// tested without sockets and without Python:
//
//   IPtLinkTransport   one WebSocket connection (real: FPtWebSocketTransport over the
//                      engine's WebSockets module; tests: a fake that records what was
//                      sent and plays the server's messages)
//   IPtServerProcess   the game-mode ptserver process (real: FPtServerProcess, which runs
//                      `python -m ptserver --once ...` and reads its port line; tests: a
//                      fake that "starts" at once)
//
// FPtWebSocketLink (Link/PtWebSocketLink.h) uses the real ones unless a test sets
// factories for fakes.

#pragma once

#include "CoreMinimal.h"

/**
 * One WebSocket connection. Every event fires on the game thread. After Close() no event
 * fires any more, and the owner may destroy the transport, but never inside one of its
 * own events (FPtWebSocketLink retires transports and frees them on its next tick).
 */
class POOLTOOLUE_API IPtLinkTransport
{
public:
	virtual ~IPtLinkTransport() = default;

	/** Connect to Url (ws://127.0.0.1:<port>). Exactly one of OnOpened or OnClosed follows. */
	virtual void Open(const FString& Url) = 0;

	/** Send one text message (UTF-8 on the wire). */
	virtual void SendText(const FString& Text) = 0;

	/** Send one binary message. */
	virtual void SendBinary(TConstArrayView<uint8> Data) = 0;

	/** Close the connection. No event follows. */
	virtual void Close() = 0;

	/** The connection is open. */
	TFunction<void()> OnOpened;

	/**
	 * One whole WebSocket message, in the order received. The transport does not say whether
	 * it was text or binary: the protocol does (a message is text unless a text message
	 * announced it with binary_follows, CONTRACT.md 3.1). The engine's WebSockets module
	 * keeps text and binary in separate queues and would reorder them, so the real
	 * transport reads the raw frames, which keep their order.
	 */
	TFunction<void(TArray<uint8>&& Message)> OnMessage;

	/** The connection could not be opened, or it closed (peer, error). Why: for logs. */
	TFunction<void(const FString& Why)> OnClosed;
};

/** How to start ptserver in game mode (CONTRACT.md 2). */
struct POOLTOOLUE_API FPtServerLaunch
{
	/** python.exe. */
	FString Python;
	/** Where `python -m ptserver` finds the ptserver package. */
	FString WorkingDirectory;
	/** Set for the server process only (PYTHONPATH, PYTHONNOUSERSITE, ...). */
	TMap<FString, FString> Environment;
	/** --numba-cache-dir (at most 99 characters on Windows); empty: not passed. */
	FString NumbaCacheDir;
	/** --session-dir; unset: not passed (the server's default); an empty string switches saving off. */
	TOptional<FString> SessionDir;
	/** --log-file (appended); empty: not passed, and the link logs the server's stderr itself. */
	FString LogFile;
	/** False passes --no-warmup. */
	bool bWarmup = true;
	/** Give up when the PTSERVER_PORT= line has not come by then (CONTRACT.md 2: 30 s). */
	double PortTimeoutSeconds = 30.0;
	/** Replaces the whole command line after the executable (tests run a Python script that serves viewer or export mode). */
	TOptional<FString> ArgumentsOverride;

	/** The game's launch: PtRuntimePaths (C10) for every path. */
	static FPtServerLaunch FromRuntimePaths();

	/** The command line after the executable: -m ptserver --once ... */
	FString BuildArguments() const;
};

/** A started ptserver process. Game thread only. */
class POOLTOOLUE_API IPtServerProcess
{
public:
	virtual ~IPtServerProcess() = default;

	/** Start the process. False with OutError if it could not be started. */
	virtual bool Start(const FPtServerLaunch& Launch, FString& OutError) = 0;

	/** Read what the process wrote so far (call it often: a full pipe stops the server). The port once its line came. */
	virtual TOptional<int32> PollPort() = 0;

	virtual bool IsRunning() = 0;

	/** The exit code once the process has ended. */
	virtual TOptional<int32> GetExitCode() = 0;

	/** The last lines the process wrote outside the port line, for error messages. */
	virtual FString GetOutputTail() const = 0;

	/** The process id, 0 before Start. */
	virtual uint32 GetProcessId() const = 0;

	/** Give the process GraceSeconds to end by itself (--once ends it when the connection closes), then kill it. Blocks. */
	virtual void Stop(double GraceSeconds) = 0;

	/** Kill the process now. */
	virtual void Kill() = 0;
};
