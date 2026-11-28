// Core (shared, owner: the integrator). The link to the Python server, as every wave C
// package sees it. Frozen for wave C.
//
// Two implementations:
//   FPtMockLink (Mock/PtMockLink.h, integrator): canned answers from ue/fixtures, no
//     Python; every package builds and tests against it.
//   the WebSocket link (C1, Link/): starts or connects to ptserver, reconnects and
//     resumes the session after a crash.
// Packages get the running link from UPtLinkSubsystem (Link/PtLinkSubsystem.h) and never
// construct the real one themselves.
//
// Threading: every call is made on the game thread, and every callback and event fires
// on the game thread, never inside the call that caused it (always later, at the
// earliest on the next tick or FPtMockLink::Flush()).
//
// Units: the protocol structs keep pooltool's units and axes (metres, right-handed);
// convert with PtUnits where a value meets the scene.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLaunch.h"
#include "Core/PtProtocol.h"
#include "Core/PtTrajectory.h"

/** Where a link is. */
enum class EPtLinkStatus : uint8
{
	/** Before Connect, after Disconnect. */
	Disconnected,
	/** Starting the server or connecting; no welcome yet. */
	Connecting,
	/** welcome received. The server may still be warming up: IsServerReady(). */
	Connected,
	/** The connection broke; a game-mode link restarts the server and resumes (C1). */
	Lost,
	/** Gave up: no server, protocol mismatch, missing fixtures. GetLastError() says why. */
	Failed,
};

/** Codes of errors the link itself reports (beside the server's PtProtocol::ErrorCode). */
namespace PtLinkError
{
	/** The connection closed before the answer came. */
	inline constexpr const TCHAR* Disconnected = TEXT("disconnected");
	/** No answer in time. */
	inline constexpr const TCHAR* Timeout = TEXT("timeout");
	/** The answer could not be read (bad JSON, a field missing, a bad trajectory frame). */
	inline constexpr const TCHAR* BadAnswer = TEXT("bad_answer");
	/** The request is not possible in this link's mode or state. */
	inline constexpr const TCHAR* NotConnected = TEXT("not_connected");
}

/** The answer to a request: the value, or the error (server's or the link's). */
template <class T>
struct TPtReply
{
	TOptional<T> Value;
	/** Code is empty when Value is set. */
	FPtError Error;

	bool IsOk() const { return Value.IsSet(); }

	static TPtReply Ok(T InValue)
	{
		TPtReply Reply;
		Reply.Value = MoveTemp(InValue);
		return Reply;
	}

	static TPtReply Fail(const FString& Code, const FString& Message)
	{
		TPtReply Reply;
		Reply.Error.Code = Code;
		Reply.Error.Message = Message;
		return Reply;
	}
};

/**
 * One shot ready to play back: its header, the stroke and the result (game mode), and
 * its parsed trajectory frame.
 */
struct POOLTOOLUE_API FPtShotData
{
	FPtShotHeader Header;
	/** Game mode (shot message): the stroke as simulated. */
	TOptional<FPtCue> Cue;
	/** Game mode (shot message): the result. */
	TOptional<FPtShotResult> Result;
	/** True when this answers replay. */
	bool bReplay = false;
	TSharedPtr<const FPtTrajectory> Trajectory;

	bool IsValid() const { return Trajectory.IsValid(); }

	/** From a shot message and its binary frame. False with OutError if the frame is bad. */
	static bool FromShot(const FPtShot& Shot, TConstArrayView<uint8> Frame, FPtShotData& Out, FString& OutError);

	/** From a shot header (show, render_frames) and its binary frame. */
	static bool FromHeader(const FPtShotHeader& Header, TConstArrayView<uint8> Frame, FPtShotData& Out, FString& OutError);
};

/** How to connect. */
struct FPtLinkOptions
{
	EPtMode Mode = EPtMode::Game;
	/** Connect here (ws://127.0.0.1:<port>); unset: in game mode the link starts ptserver (C1). */
	TOptional<FString> ServerUrl;
	/** Game mode: resume this session right after connecting. */
	TOptional<FString> Session;
	/** Sent as hello.client. */
	FString ClientName = TEXT("PoolToolUE");

	/** From the command line (PtLaunch). */
	static FPtLinkOptions FromCommandLine()
	{
		FPtLinkOptions Options;
		Options.Mode = PtLaunch::GetMode();
		Options.ServerUrl = PtLaunch::GetServerUrl();
		return Options;
	}
};

DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnLinkStatus, EPtLinkStatus /*Status*/);
DECLARE_MULTICAST_DELEGATE(FPtOnServerReady);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnLinkState, const FPtState& /*State*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnLinkError, const FPtError& /*Error*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FPtOnShowRequest, int64 /*RequestId*/, const FPtShow& /*Show*/, const TArray<FPtShotData>& /*Shots*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FPtOnRenderFramesRequest, int64 /*RequestId*/, const FPtRenderFrames& /*Request*/, const FPtShotData& /*Shot*/);

using FPtOnStateReply = TFunction<void(const TPtReply<FPtState>&)>;
using FPtOnPlaceCueBallReply = TFunction<void(const TPtReply<FPtPlaceCueBallAck>&)>;
using FPtOnCallShotReply = TFunction<void(const TPtReply<FPtCallShotAck>&)>;
using FPtOnShotReply = TFunction<void(const TPtReply<FPtShotData>&)>;

/** The link to ptserver (CONTRACT.md 2 and 3). */
class POOLTOOLUE_API IPtLink
{
public:
	virtual ~IPtLink() = default;

	/** "mock" or "websocket", for logs. */
	virtual FString GetName() const = 0;

	/** Start (or connect to) the server and say hello. Status goes Connecting, then Connected or Failed. */
	virtual void Connect(const FPtLinkOptions& Options) = 0;

	/** Close the connection (and stop a server this link started). Pending requests fail with Disconnected. */
	virtual void Disconnect() = 0;

	virtual EPtLinkStatus GetStatus() const = 0;

	/** The options of the last Connect. */
	virtual const FPtLinkOptions& GetOptions() const = 0;

	/** The welcome of the current connection; unset before it came. */
	virtual const TOptional<FPtWelcome>& GetWelcome() const = 0;

	/** Warm-up done: welcome.ready, or the ready event came. Requests work before, just slower. */
	virtual bool IsServerReady() const = 0;

	/** The last state received (answer or event); unset before the first. */
	virtual const TOptional<FPtState>& GetLastState() const = 0;

	/** The last error event or link problem, for the HUD and logs. */
	virtual const FPtError& GetLastError() const = 0;

	// -- Game mode: requests to the server. Each callback runs exactly once. -------------

	virtual void NewGame(const FPtNewGame& Request, FPtOnStateReply OnReply) = 0;
	virtual void PlaceCueBall(const FPtPlaceCueBall& Request, FPtOnPlaceCueBallReply OnReply) = 0;
	virtual void CallShot(const FPtCallShot& Request, FPtOnCallShotReply OnReply) = 0;
	/** The shot; the state for the next shot follows as an OnState event. */
	virtual void Shoot(const FPtShoot& Request, FPtOnShotReply OnReply) = 0;
	virtual void Replay(int32 ShotIndex, FPtOnShotReply OnReply) = 0;

	// -- Viewer and export mode: answers to the server's requests. -----------------------

	/** Answer show with ack (the user closed the viewer). */
	virtual void AnswerShow(int64 RequestId) = 0;
	/** One part of the answer to render_frames: these image frames (PtImageFrame::Encode), more to come or not. */
	virtual void AnswerRenderFrames(int64 RequestId, const TArray<TArray<uint8>>& ImageFrames, bool bMore) = 0;
	/** Answer a server request with error. */
	virtual void AnswerError(int64 RequestId, const FString& Code, const FString& Message) = 0;

	// -- Events (game thread). -------------------------------------------------------------

	FPtOnLinkStatus OnStatusChanged;
	/** welcome.ready was false and the ready event came. */
	FPtOnServerReady OnServerReady;
	/** Every state: answers to new_game (also passed to the callback) and the events after a shot or resume. */
	FPtOnLinkState OnState;
	/** Error events and link problems that answer no request. */
	FPtOnLinkError OnError;
	/** Viewer mode: Python sent show. Answer with AnswerShow when the user closes the viewer. */
	FPtOnShowRequest OnShowRequest;
	/** Export mode: Python sent render_frames. Answer with AnswerRenderFrames parts. */
	FPtOnRenderFramesRequest OnRenderFramesRequest;
};
