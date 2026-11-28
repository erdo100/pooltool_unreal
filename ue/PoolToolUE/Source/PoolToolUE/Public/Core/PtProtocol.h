// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.
//
// Protocol v1 between Unreal and ptserver, as fixed in ue_port/CONTRACT.md section 3,
// with FJsonObject (de)serialization for every message. The Python reference is
// ptserver/protocol.py.
//
// Every struct holds the values as they are on the wire: pooltool's units (metres,
// seconds, degrees) and axes. Convert with PtUnits at the point of use, never here.
//
// Each struct has
//   void ToJson(FJsonObject& Json) const;       writes its fields (no envelope)
//   static bool FromJson(const FJsonObject& Json, F... & Out, FString& OutError);
// FromJson follows the contract's rules: required fields must be present with the
// right JSON type (a boolean is never a number, a number is never a string), integers
// must be integral, "X or null" fields and optional fields may be missing or null, and
// unknown fields are ignored. Value ranges (V0 > 0, |a| <= 1, ...) are the server's to
// check, since Python is the referee.
//
// A message is the envelope (type, id, re, binary_follows, more) plus one body struct:
//   PtProtocol::Build(Body, Envelope) -> FJsonObject, PtProtocol::Serialize -> text,
//   PtProtocol::Parse(text) -> FPtIncoming, PtProtocol::ReadBody(Incoming, Body).

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Core/PtUnits.h"

namespace PtProtocol
{
	inline constexpr int32 Version = 1;
	inline constexpr int64 MaxMessageBytes = 256ll * 1024 * 1024;
	inline constexpr const TCHAR* Host = TEXT("127.0.0.1");
	/** python -m ptserver prints one stdout line: this prefix and the port. */
	inline constexpr const TCHAR* PortLinePrefix = TEXT("PTSERVER_PORT=");
	/**
	 * Wave E: a header of the WebSocket handshake. The engine's client sends the Origin
	 * http://127.0.0.1 like a browser page on that address would; ptserver refuses browser
	 * origins (CONTRACT.md 2) unless this header is there, which no page can add.
	 */
	inline constexpr const TCHAR* ClientHeader = TEXT("X-PtServer-Client");

	/**
	 * Frames of an export (CONTRACT.md 3.3, render_frames): frame i shows t = i / fps,
	 * N = floor(t_end * fps + 1e-9) + 1, as ptserver.frames.expected_frame_count.
	 */
	inline int32 ExpectedFrameCount(double EndTime, double Fps)
	{
		return static_cast<int32>(FMath::FloorToDouble(FMath::Max(0.0, EndTime) * Fps + 1e-9)) + 1;
	}

	/** Envelope keys; never used as field names. */
	namespace Key
	{
		inline constexpr const TCHAR* Type = TEXT("type");
		inline constexpr const TCHAR* Id = TEXT("id");
		inline constexpr const TCHAR* Re = TEXT("re");
		inline constexpr const TCHAR* BinaryFollows = TEXT("binary_follows");
		inline constexpr const TCHAR* More = TEXT("more");
	}

	namespace Mode
	{
		inline constexpr const TCHAR* Game = TEXT("game");
		inline constexpr const TCHAR* Viewer = TEXT("viewer");
		inline constexpr const TCHAR* Export = TEXT("export");
	}

	namespace MsgType
	{
		inline constexpr const TCHAR* Hello = TEXT("hello");
		inline constexpr const TCHAR* Welcome = TEXT("welcome");
		inline constexpr const TCHAR* Ready = TEXT("ready");
		inline constexpr const TCHAR* NewGame = TEXT("new_game");
		inline constexpr const TCHAR* State = TEXT("state");
		inline constexpr const TCHAR* PlaceCueBall = TEXT("place_cue_ball");
		inline constexpr const TCHAR* CallShot = TEXT("call_shot");
		inline constexpr const TCHAR* Shoot = TEXT("shoot");
		inline constexpr const TCHAR* Shot = TEXT("shot");
		inline constexpr const TCHAR* Replay = TEXT("replay");
		inline constexpr const TCHAR* Show = TEXT("show");
		inline constexpr const TCHAR* RenderFrames = TEXT("render_frames");
		inline constexpr const TCHAR* Frames = TEXT("frames");
		inline constexpr const TCHAR* Ack = TEXT("ack");
		inline constexpr const TCHAR* Error = TEXT("error");
	}

	namespace ErrorCode
	{
		inline constexpr const TCHAR* BadMessage = TEXT("bad_message");
		inline constexpr const TCHAR* UnknownType = TEXT("unknown_type");
		inline constexpr const TCHAR* ProtocolMismatch = TEXT("protocol_mismatch");
		inline constexpr const TCHAR* InvalidField = TEXT("invalid_field");
		inline constexpr const TCHAR* NotAllowed = TEXT("not_allowed");
		inline constexpr const TCHAR* NotFound = TEXT("not_found");
		inline constexpr const TCHAR* Internal = TEXT("internal");
	}

	/** Values of state.ball_in_hand. */
	namespace BallInHand
	{
		inline constexpr const TCHAR* None = TEXT("NONE");
		inline constexpr const TCHAR* Anywhere = TEXT("ANYWHERE");
		inline constexpr const TCHAR* BehindLine = TEXT("BEHIND_LINE");
		inline constexpr const TCHAR* Semicircle = TEXT("SEMICIRCLE");
	}
}

/** pooltool's motion state of a ball (Ball.motion). */
enum class EPtMotion : int32
{
	Stationary = 0,
	Spinning = 1,
	Sliding = 2,
	Rolling = 3,
	Pocketed = 4,
	Airborne = 5,
	/** pooltool's off_table; only with 3D physics. */
	OffTable = 6,
};

// ---------------------------------------------------------------------------------
// Envelope

struct POOLTOOLUE_API FPtEnvelope
{
	FString Type;
	/** Set on a request: each side numbers its own requests from 1. */
	TOptional<int64> Id;
	/** Set on an answer: the id of the request it answers. */
	TOptional<int64> Re;
	/** The next BinaryFollows WebSocket messages are binary and belong to this one. */
	int32 BinaryFollows = 0;
	/** On an answer in parts: true on every part but the last. */
	bool bMore = false;

	/** Writes type, and id, re, binary_follows (if > 0) and more (if true). */
	void ToJson(FJsonObject& Json) const;
	/** protocol.decode's rules: a non-empty string type; id, re, binary_follows non-negative integers; more a boolean. */
	static bool FromJson(const FJsonObject& Json, FPtEnvelope& Out, FString& OutError);
};

// ---------------------------------------------------------------------------------
// Common types (CONTRACT.md 3.2)

struct POOLTOOLUE_API FPtPlayer
{
	FString Name;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtPlayer& Out, FString& OutError);
};

struct POOLTOOLUE_API FPtEventAgent
{
	FString Id;
	/** AgentType value: null, cue, ball, pocket, linear_cushion_segment, circular_cushion_segment. */
	FString Type;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtEventAgent& Out, FString& OutError);
};

struct POOLTOOLUE_API FPtEvent
{
	/** Seconds from the strike. */
	double Time = 0.0;
	/** EventType value: ball_ball, ball_linear_cushion, ball_pocket, stick_ball, ... */
	FString Type;
	TArray<FPtEventAgent> Agents;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtEvent& Out, FString& OutError);
};

struct POOLTOOLUE_API FPtBall
{
	FString Id;
	/** Ball centre, metres, pooltool's axes. */
	PoolToolCore::PtVector Pos;
	/** EPtMotion as an integer, as sent. */
	int32 Motion = 0;
	bool bOnTable = true;
	/** Metres. */
	double Radius = 0.0;
	/** pooltool's BallSet name; the model is <ball_set>/<id>. */
	TOptional<FString> BallSet;

	EPtMotion GetMotion() const { return static_cast<EPtMotion>(Motion); }

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtBall& Out, FString& OutError);
};

/** A ball of a shot sent without game state (show, render_frames). */
struct POOLTOOLUE_API FPtShotBall
{
	FString Id;
	double Radius = 0.0;
	TOptional<FString> BallSet;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtShotBall& Out, FString& OutError);
};

/** TableGeometry.box: outer extent with rails, metres. */
struct POOLTOOLUE_API FPtTableBox
{
	double XMin = 0.0;
	double XMax = 0.0;
	double YMin = 0.0;
	double YMax = 0.0;
	/** Rail top. */
	double Top = 0.0;
	/** -height. */
	double Floor = 0.0;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtTableBox& Out, FString& OutError);
};

struct POOLTOOLUE_API FPtLinearCushion
{
	FString Id;
	/** z is the nose height. */
	PoolToolCore::PtVector P1;
	PoolToolCore::PtVector P2;
	double NoseRadius = 0.0;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtLinearCushion& Out, FString& OutError);
};

struct POOLTOOLUE_API FPtCircularCushion
{
	FString Id;
	PoolToolCore::PtVector Center;
	double Radius = 0.0;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtCircularCushion& Out, FString& OutError);
};

/** TableGeometry.cushions. */
struct POOLTOOLUE_API FPtCushions
{
	TArray<FPtLinearCushion> Linear;
	TArray<FPtCircularCushion> Circular;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtCushions& Out, FString& OutError);
};

struct POOLTOOLUE_API FPtPocket
{
	FString Id;
	PoolToolCore::PtVector Center;
	double Radius = 0.0;
	double Depth = 0.0;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtPocket& Out, FString& OutError);
};

/** TableGeometry.diamonds: sights on the rail top (metres). */
struct POOLTOOLUE_API FPtDiamonds
{
	/** y of each sight on the long rails. */
	TArray<double> Long;
	/** x of each sight on the short rails. */
	TArray<double> Short;
	/** Outside the cushion line: left rail at x = -Offset, right rail at x = w + Offset, likewise for y. */
	double Offset = 0.0;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtDiamonds& Out, FString& OutError);
};

/** An RGB colour, 0 to 1 per channel, as sent (doubles, so it round-trips exactly). */
struct POOLTOOLUE_API FPtRgb
{
	double R = 0.0;
	double G = 0.0;
	double B = 0.0;

	FLinearColor ToLinearColor() const { return FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B)); }
};

/**
 * TableGeometry.carom: what the procedural carom table is built from (only when model is
 * null). Only the surface, the cushion height and the nose radius come from pooltool;
 * the rest are A5's design values that C3 may change.
 */
struct POOLTOOLUE_API FPtCaromTable
{
	/** Polyline of (distance outwards, height) in metres; (0, 0) is the surface edge at the cloth. */
	TArray<FVector2D> CushionProfile;
	double RailWidth = 0.0;
	double RailTop = 0.0;
	double SlateThickness = 0.0;
	double ApronDepth = 0.0;
	double LegSize = 0.0;
	double LegInset = 0.0;
	double DiamondRadius = 0.0;
	FPtRgb Cloth;
	FPtRgb Rail;
	FPtRgb Diamond;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtCaromTable& Out, FString& OutError);
};

/** TableGeometry (A5, ptserver.geometry.table_geometry). */
struct POOLTOOLUE_API FPtTableGeometry
{
	/** POCKET, BILLIARD, SNOOKER or OTHER. */
	FString TableType;
	/** pooltool's model folder; unset: build the table procedurally (carom tables). */
	TOptional<FString> Model;
	/** Playing surface 0 <= x <= W, 0 <= y <= L at z = 0, metres. */
	double W = 0.0;
	double L = 0.0;
	double Height = 0.0;
	double LightsHeight = 0.0;
	FPtTableBox Box;
	FPtCushions Cushions;
	/** Empty for carom tables. */
	TArray<FPtPocket> Pockets;
	/** Optional: playing surface edge to the rail, metres. */
	TOptional<double> CushionWidth;
	/** Optional: cushion nose above the cloth, metres. */
	TOptional<double> CushionHeight;
	/** Optional: the sights on the rails. */
	TOptional<FPtDiamonds> Diamonds;
	/** Only when Model is unset: the procedural carom table. */
	TOptional<FPtCaromTable> Carom;

	/** Whether Unreal builds this table procedurally (no model). */
	bool IsProcedural() const { return !Model.IsSet(); }

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtTableGeometry& Out, FString& OutError);
};

struct POOLTOOLUE_API FPtCamera
{
	PoolToolCore::PtVector Position;
	PoolToolCore::PtVector LookAt;
	/** The camera's up direction (matters for a view straight down); unset: Unreal's default. */
	TOptional<PoolToolCore::PtVector> Up;
	/** Horizontal field of view in degrees; unset: Unreal's default. */
	TOptional<double> Fov;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtCamera& Out, FString& OutError);
};

/** The JSON part of a shot; its trajectory frame follows as binary (FPtTrajectory). */
struct POOLTOOLUE_API FPtShotHeader
{
	int32 Index = 0;
	/** Nominal sample spacing of the trajectory frame, seconds. */
	double Dt = 0.0;
	/** Time of the shot's last event (System.t); pocket drops may run longer. */
	double Duration = 0.0;
	TArray<FPtEvent> Events;
	/** Only in show and render_frames. */
	TOptional<FPtTableGeometry> Table;
	/** Only in show and render_frames. */
	TOptional<TArray<FPtShotBall>> Balls;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtShotHeader& Out, FString& OutError);
};

/** welcome.game_defaults: one game type's default table, ball set and radius. */
struct POOLTOOLUE_API FPtGameDefaults
{
	/** TableName member name. */
	FString TableName;
	TOptional<FString> BallSet;
	/** Metres. */
	double BallRadius = 0.0;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtGameDefaults& Out, FString& OutError);
};

/** state.settings */
struct POOLTOOLUE_API FPtSettings
{
	bool bEnforceRules = false;
	bool bThreeDimensional = false;
	bool bCueCollision = true;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtSettings& Out, FString& OutError);
};

/** shot.cue: the stroke as simulated. */
struct POOLTOOLUE_API FPtCue
{
	double V0 = 0.0;
	double Phi = 0.0;
	double Theta = 0.0;
	double A = 0.0;
	double B = 0.0;
	TOptional<FString> CueBall;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtCue& Out, FString& OutError);
};

/** shot.result */
struct POOLTOOLUE_API FPtShotResult
{
	FString Player;
	bool bLegal = true;
	FString Reason;
	bool bTurnOver = false;
	bool bGameOver = false;
	TOptional<FString> Winner;
	/** Player name to score after the shot. */
	TMap<FString, double> Score;
	/** Balls pocketed in this shot. */
	TArray<FString> Potted;
	int32 NextPlayer = 0;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtShotResult& Out, FString& OutError);
};

// ---------------------------------------------------------------------------------
// Messages (CONTRACT.md 3.3). MessageType is the envelope's type.

/** U -> P request; answer welcome or error. */
struct POOLTOOLUE_API FPtHello
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Hello;
	int32 Protocol = PtProtocol::Version;
	/** PtProtocol::Mode; must equal the server's. */
	FString Mode;
	TOptional<FString> Client;
	/** Game mode: resume this saved game (CONTRACT.md 3.3, "Sessions"). */
	TOptional<FString> Session;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtHello& Out, FString& OutError);
};

/** P -> U answer to hello. */
struct POOLTOOLUE_API FPtWelcome
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Welcome;
	int32 Protocol = PtProtocol::Version;
	FString PooltoolVersion;
	FString PtserverVersion;
	FString Mode;
	/** Warm-up done; if false, one ready event follows. */
	bool bReady = false;
	/** GameType member names: EIGHTBALL, NINEBALL, THREECUSHION, SNOOKER, SUMTOTHREE. */
	TArray<FString> GameTypes;
	/** TableName member names: SEVEN_FOOT_SHOWOOD, SNOOKER_GENERIC, ... */
	TArray<FString> Tables;
	/** The current table if there is one (a resumed game). */
	TOptional<FPtTableGeometry> Table;
	TOptional<FString> BallSet;
	TOptional<double> BallRadius;
	/** Game mode: every table the server offers, by TableName (optional). */
	TOptional<TMap<FString, FPtTableGeometry>> TableGeometries;
	/** Game mode: each game type's defaults, by GameTypeName (optional). */
	TOptional<TMap<FString, FPtGameDefaults>> GameDefaults;
	/** Whether the optional field session was sent (it may be sent as null). */
	bool bHasSession = false;
	/** Game mode: the running session's id; unset before the first new_game. */
	TOptional<FString> Session;
	/** Game mode: true when this hello resumed a session (optional). */
	TOptional<bool> Resumed;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtWelcome& Out, FString& OutError);
};

/** P -> U event after a welcome with ready: false. No fields. */
struct POOLTOOLUE_API FPtReady
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Ready;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtReady& Out, FString& OutError);
};

/** U -> P request; answer state (with table). */
struct POOLTOOLUE_API FPtNewGame
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::NewGame;
	FString GameType;
	/** Unset: the game type's default table (sent as null). */
	TOptional<FString> Table;
	/** Unset: pooltool's default players (sent as null). */
	TOptional<TArray<FPtPlayer>> Players;
	bool bEnforceRules = false;
	bool bThreeDimensional = false;
	bool bCueCollision = true;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtNewGame& Out, FString& OutError);
};

/** P -> U answer to new_game, and an event after every shot. */
struct POOLTOOLUE_API FPtState
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::State;
	FString GameType;
	FString TableName;
	/** Only in the answer to new_game (and after a resume). */
	TOptional<FPtTableGeometry> Table;
	TOptional<FString> BallSet;
	double BallRadius = 0.0;
	FPtSettings Settings;
	TArray<FPtPlayer> Players;
	/** Index into Players. */
	int32 ActivePlayer = 0;
	TMap<FString, double> Scores;
	int32 ShotNumber = 0;
	/** pooltool's turn_number. */
	int32 Inning = 0;
	/** Every ball, pocketed ones included (bOnTable false). */
	TArray<FPtBall> Balls;
	/** The ball the active player strikes. */
	FString CueBall;
	/** PtProtocol::BallInHand. */
	FString BallInHand;
	/** Balls the player may place; unset (null): all. */
	TOptional<TArray<FString>> Movable;
	/** Balls the player may strike; unset (null): all. */
	TOptional<TArray<FString>> Cueable;
	/** pooltool's hittable. */
	TArray<FString> LegalTargets;
	/** Whether a call is required before shoot. */
	bool bCallShot = false;
	TOptional<FString> BallCall;
	TOptional<FString> PocketCall;
	bool bGameOver = false;
	TOptional<FString> Winner;
	/** Ruleset messages since the previous state, for the HUD. */
	TArray<FString> Log;
	/** In the answer to new_game and after a resume: the session id (optional). */
	TOptional<FString> Session;
	/** True in the state that follows a resuming hello (optional). */
	TOptional<bool> Resumed;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtState& Out, FString& OutError);
};

/** U -> P request (ball in hand); answer FPtPlaceCueBallAck. */
struct POOLTOOLUE_API FPtPlaceCueBall
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::PlaceCueBall;
	/** Unset: the state's cue_ball (sent as null). */
	TOptional<FString> Ball;
	/** Metres on the table; PtUnits::ToPooltoolTablePoint. */
	FPtVec2 Pos;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtPlaceCueBall& Out, FString& OutError);
};

/** P -> U ack answering place_cue_ball. */
struct POOLTOOLUE_API FPtPlaceCueBallAck
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Ack;
	bool bOk = false;
	/** Empty when bOk. */
	FString Reason;
	/** As placed (the server sets z); may be absent when not ok. */
	TOptional<PoolToolCore::PtVector> Pos;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtPlaceCueBallAck& Out, FString& OutError);
};

/** U -> P request; answer FPtCallShotAck. */
struct POOLTOOLUE_API FPtCallShot
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::CallShot;
	FString Ball;
	FString Pocket;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtCallShot& Out, FString& OutError);
};

/** P -> U ack answering call_shot. */
struct POOLTOOLUE_API FPtCallShotAck
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Ack;
	bool bOk = false;
	FString Reason;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtCallShotAck& Out, FString& OutError);
};

/** U -> P request; answer shot + 1 binary, then a state event. */
struct POOLTOOLUE_API FPtShoot
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Shoot;
	/** Cue speed at impact, m/s, > 0. */
	double V0 = 0.0;
	/** pooltool's aim angle in degrees: 0 toward +x, 90 toward +y; PtUnits::PhiFromYaw. */
	double Phi = 0.0;
	/** Cue elevation in degrees, 0 level, up to 90. */
	double Theta = 0.0;
	/** Side spin, -1 to 1 (+1 the ball's left side). */
	double A = 0.0;
	/** Top/bottom, -1 to 1 (+1 the top). */
	double B = 0.0;
	/** Unset: the state's cue_ball (sent as null). */
	TOptional<FString> CueBall;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtShoot& Out, FString& OutError);
};

/** P -> U answer to shoot or replay; binary_follows 1 (the trajectory frame). */
struct POOLTOOLUE_API FPtShot
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Shot;
	/** Its fields are at the top level of the shot message. */
	FPtShotHeader Header;
	FPtCue Cue;
	FPtShotResult Result;
	/** True when answering replay. */
	bool bReplay = false;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtShot& Out, FString& OutError);
};

/** U -> P request; answer the same shot again with replay: true, or error not_found. */
struct POOLTOOLUE_API FPtReplay
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Replay;
	int32 ShotIndex = 0;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtReplay& Out, FString& OutError);
};

/** P -> U request (viewer mode); binary_follows = Shots.Num(); answer FPtAck when the user closes the viewer. */
struct POOLTOOLUE_API FPtShow
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Show;
	FString Title;
	TOptional<FPtCamera> Camera;
	/** Start in parallel mode (all shots at once). */
	bool bParallel = false;
	/** With table and balls; one trajectory frame per shot follows, in this order. */
	TArray<FPtShotHeader> Shots;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtShow& Out, FString& OutError);
};

/** P -> U request (export mode); binary_follows 1; answer FPtFrames in parts. */
struct POOLTOOLUE_API FPtRenderFrames
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::RenderFrames;
	/** With table and balls. */
	FPtShotHeader Shot;
	int32 Width = 0;
	int32 Height = 0;
	/** Frames per simulated second; frame i shows t = i / fps. */
	double Fps = 0.0;
	TOptional<FPtCamera> Camera;
	/** One channel instead of three. */
	bool bGray = false;
	/** Draw the HUD into the frames (optional, default false). */
	bool bHud = false;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtRenderFrames& Out, FString& OutError);
};

/**
 * U -> P answer to render_frames, in parts: Count image frames follow
 * (envelope binary_follows = Count, omitted when 0; more = true but on the last part).
 */
struct POOLTOOLUE_API FPtFrames
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Frames;
	int32 Count = 0;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtFrames& Out, FString& OutError);
};

/** An ack without fields (the answer to show). */
struct POOLTOOLUE_API FPtAck
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Ack;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtAck& Out, FString& OutError);
};

/** Both directions, answer (re set) or event. */
struct POOLTOOLUE_API FPtError
{
	static constexpr const TCHAR* MessageType = PtProtocol::MsgType::Error;
	/** PtProtocol::ErrorCode. */
	FString Code;
	/** For logs, English. */
	FString Message;

	void ToJson(FJsonObject& Json) const;
	static bool FromJson(const FJsonObject& Json, FPtError& Out, FString& OutError);
};

// ---------------------------------------------------------------------------------
// Whole messages

/** A received text message: its envelope and the JSON object its body is read from. */
struct FPtIncoming
{
	FPtEnvelope Envelope;
	TSharedPtr<FJsonObject> Json;
};

namespace PtProtocol
{
	/**
	 * Parse one WebSocket text message. False with OutError for anything the server
	 * would answer with bad_message: not JSON, not an object, no string type, a bad
	 * envelope key.
	 */
	POOLTOOLUE_API bool Parse(const FString& Text, FPtIncoming& Out, FString& OutError);

	/**
	 * Compact JSON text of a message. False with OutError if a number is NaN or
	 * infinite (JSON has none; the server would refuse the message).
	 */
	POOLTOOLUE_API bool Serialize(const TSharedRef<FJsonObject>& Json, FString& OutText, FString& OutError);

	/** A message: the envelope (its Type set from TBody::MessageType) and Body's fields. */
	template <class TBody>
	TSharedRef<FJsonObject> Build(const TBody& Body, FPtEnvelope Envelope = FPtEnvelope())
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Envelope.Type = TBody::MessageType;
		Envelope.ToJson(*Json);
		Body.ToJson(*Json);
		return Json;
	}

	/** Build a request with this id. */
	template <class TBody>
	TSharedRef<FJsonObject> BuildRequest(const TBody& Body, int64 Id, int32 BinaryFollows = 0)
	{
		FPtEnvelope Envelope;
		Envelope.Id = Id;
		Envelope.BinaryFollows = BinaryFollows;
		return Build(Body, Envelope);
	}

	/** Build the answer to the request with this id. */
	template <class TBody>
	TSharedRef<FJsonObject> BuildAnswer(const TBody& Body, int64 Re, int32 BinaryFollows = 0, bool bMore = false)
	{
		FPtEnvelope Envelope;
		Envelope.Re = Re;
		Envelope.BinaryFollows = BinaryFollows;
		Envelope.bMore = bMore;
		return Build(Body, Envelope);
	}

	/** Read the body of a parsed message. The caller has checked Envelope.Type. */
	template <class TBody>
	bool ReadBody(const FPtIncoming& Incoming, TBody& Out, FString& OutError)
	{
		if (!Incoming.Json.IsValid())
		{
			OutError = TEXT("no message to read");
			return false;
		}
		return TBody::FromJson(*Incoming.Json, Out, OutError);
	}
}
