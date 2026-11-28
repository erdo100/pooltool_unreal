// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.
//
// Field names and kinds follow ue_port/CONTRACT.md 3.2 and 3.3 one to one. Where the
// contract says "X or null" the field is written as null when unset; where it says a
// field appears only sometimes (state.table, the shot header's table and balls,
// hello.client, camera.fov, the place_cue_ball ack's pos) it is left out when unset.

#include "Core/PtProtocol.h"

#include "Policies/CondensedJsonPrintPolicy.h"
#include "Core/PtJson.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

// ---------------------------------------------------------------------------------
// Envelope

void FPtEnvelope::ToJson(FJsonObject& Json) const
{
	Json.SetField(PtProtocol::Key::Type, PtJson::String(Type));
	if (Id.IsSet())
	{
		Json.SetField(PtProtocol::Key::Id, PtJson::Integer(Id.GetValue()));
	}
	if (Re.IsSet())
	{
		Json.SetField(PtProtocol::Key::Re, PtJson::Integer(Re.GetValue()));
	}
	if (BinaryFollows > 0)
	{
		Json.SetField(PtProtocol::Key::BinaryFollows, PtJson::Integer(BinaryFollows));
	}
	if (bMore)
	{
		Json.SetField(PtProtocol::Key::More, PtJson::Bool(true));
	}
}

bool FPtEnvelope::FromJson(const FJsonObject& Json, FPtEnvelope& Out, FString& OutError)
{
	Out = FPtEnvelope();
	FPtJsonReader Read(Json);
	Read.String(PtProtocol::Key::Type, Out.Type);
	Read.OptionalCount(PtProtocol::Key::Id, Out.Id);
	Read.OptionalCount(PtProtocol::Key::Re, Out.Re);
	TOptional<int64> BinaryFollows;
	Read.OptionalCount(PtProtocol::Key::BinaryFollows, BinaryFollows);
	Read.OptionalFlag(PtProtocol::Key::More, Out.bMore);
	if (!Read.Finish(OutError))
	{
		return false;
	}
	if (Out.Type.IsEmpty())
	{
		OutError = TEXT("a message needs a non-empty string 'type'");
		return false;
	}
	if (BinaryFollows.IsSet())
	{
		if (BinaryFollows.GetValue() > MAX_int32)
		{
			OutError = TEXT("'binary_follows' is too large");
			return false;
		}
		Out.BinaryFollows = static_cast<int32>(BinaryFollows.GetValue());
	}
	return true;
}

// ---------------------------------------------------------------------------------
// Common types

void FPtPlayer::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("name"), PtJson::String(Name));
}

bool FPtPlayer::FromJson(const FJsonObject& Json, FPtPlayer& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("name"), Out.Name);
	return Read.Finish(OutError);
}

void FPtEventAgent::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("id"), PtJson::String(Id));
	Json.SetField(TEXT("type"), PtJson::String(Type));
}

bool FPtEventAgent::FromJson(const FJsonObject& Json, FPtEventAgent& Out, FString& OutError)
{
	// An agent object is nested, so its "id" and "type" are ordinary fields here.
	FPtJsonReader Read(Json);
	Read.String(TEXT("id"), Out.Id);
	Read.String(TEXT("type"), Out.Type);
	return Read.Finish(OutError);
}

void FPtEvent::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("time"), PtJson::Number(Time));
	Json.SetField(TEXT("type"), PtJson::String(Type));
	Json.SetField(TEXT("agents"), PtJson::Objects(Agents));
}

bool FPtEvent::FromJson(const FJsonObject& Json, FPtEvent& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Number(TEXT("time"), Out.Time);
	Read.String(TEXT("type"), Out.Type);
	Read.Objects(TEXT("agents"), Out.Agents);
	return Read.Finish(OutError);
}

void FPtBall::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("id"), PtJson::String(Id));
	Json.SetField(TEXT("pos"), PtJson::Vec3(Pos));
	Json.SetField(TEXT("motion"), PtJson::Integer(Motion));
	Json.SetField(TEXT("on_table"), PtJson::Bool(bOnTable));
	Json.SetField(TEXT("radius"), PtJson::Number(Radius));
	Json.SetField(TEXT("ball_set"), PtJson::OptionalString(BallSet));
}

bool FPtBall::FromJson(const FJsonObject& Json, FPtBall& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("id"), Out.Id);
	Read.Vec3(TEXT("pos"), Out.Pos);
	Read.Integer(TEXT("motion"), Out.Motion);
	Read.Bool(TEXT("on_table"), Out.bOnTable);
	Read.Number(TEXT("radius"), Out.Radius);
	Read.OptionalString(TEXT("ball_set"), Out.BallSet);
	return Read.Finish(OutError);
}

void FPtShotBall::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("id"), PtJson::String(Id));
	Json.SetField(TEXT("radius"), PtJson::Number(Radius));
	Json.SetField(TEXT("ball_set"), PtJson::OptionalString(BallSet));
}

bool FPtShotBall::FromJson(const FJsonObject& Json, FPtShotBall& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("id"), Out.Id);
	Read.Number(TEXT("radius"), Out.Radius);
	Read.OptionalString(TEXT("ball_set"), Out.BallSet);
	return Read.Finish(OutError);
}

void FPtTableBox::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("x_min"), PtJson::Number(XMin));
	Json.SetField(TEXT("x_max"), PtJson::Number(XMax));
	Json.SetField(TEXT("y_min"), PtJson::Number(YMin));
	Json.SetField(TEXT("y_max"), PtJson::Number(YMax));
	Json.SetField(TEXT("top"), PtJson::Number(Top));
	Json.SetField(TEXT("floor"), PtJson::Number(Floor));
}

bool FPtTableBox::FromJson(const FJsonObject& Json, FPtTableBox& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Number(TEXT("x_min"), Out.XMin);
	Read.Number(TEXT("x_max"), Out.XMax);
	Read.Number(TEXT("y_min"), Out.YMin);
	Read.Number(TEXT("y_max"), Out.YMax);
	Read.Number(TEXT("top"), Out.Top);
	Read.Number(TEXT("floor"), Out.Floor);
	return Read.Finish(OutError);
}

void FPtLinearCushion::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("id"), PtJson::String(Id));
	Json.SetField(TEXT("p1"), PtJson::Vec3(P1));
	Json.SetField(TEXT("p2"), PtJson::Vec3(P2));
	Json.SetField(TEXT("nose_radius"), PtJson::Number(NoseRadius));
}

bool FPtLinearCushion::FromJson(const FJsonObject& Json, FPtLinearCushion& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("id"), Out.Id);
	Read.Vec3(TEXT("p1"), Out.P1);
	Read.Vec3(TEXT("p2"), Out.P2);
	Read.Number(TEXT("nose_radius"), Out.NoseRadius);
	return Read.Finish(OutError);
}

void FPtCircularCushion::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("id"), PtJson::String(Id));
	Json.SetField(TEXT("center"), PtJson::Vec3(Center));
	Json.SetField(TEXT("radius"), PtJson::Number(Radius));
}

bool FPtCircularCushion::FromJson(const FJsonObject& Json, FPtCircularCushion& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("id"), Out.Id);
	Read.Vec3(TEXT("center"), Out.Center);
	Read.Number(TEXT("radius"), Out.Radius);
	return Read.Finish(OutError);
}

void FPtCushions::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("linear"), PtJson::Objects(Linear));
	Json.SetField(TEXT("circular"), PtJson::Objects(Circular));
}

bool FPtCushions::FromJson(const FJsonObject& Json, FPtCushions& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Objects(TEXT("linear"), Out.Linear);
	Read.Objects(TEXT("circular"), Out.Circular);
	return Read.Finish(OutError);
}

void FPtPocket::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("id"), PtJson::String(Id));
	Json.SetField(TEXT("center"), PtJson::Vec3(Center));
	Json.SetField(TEXT("radius"), PtJson::Number(Radius));
	Json.SetField(TEXT("depth"), PtJson::Number(Depth));
}

bool FPtPocket::FromJson(const FJsonObject& Json, FPtPocket& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("id"), Out.Id);
	Read.Vec3(TEXT("center"), Out.Center);
	Read.Number(TEXT("radius"), Out.Radius);
	Read.Number(TEXT("depth"), Out.Depth);
	return Read.Finish(OutError);
}

void FPtDiamonds::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("long"), PtJson::Numbers(Long));
	Json.SetField(TEXT("short"), PtJson::Numbers(Short));
	Json.SetField(TEXT("offset"), PtJson::Number(Offset));
}

bool FPtDiamonds::FromJson(const FJsonObject& Json, FPtDiamonds& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Numbers(TEXT("long"), Out.Long);
	Read.Numbers(TEXT("short"), Out.Short);
	Read.Number(TEXT("offset"), Out.Offset);
	return Read.Finish(OutError);
}

void FPtCaromTable::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("cushion_profile"), PtJson::Vec2List(CushionProfile));
	Json.SetField(TEXT("rail_width"), PtJson::Number(RailWidth));
	Json.SetField(TEXT("rail_top"), PtJson::Number(RailTop));
	Json.SetField(TEXT("slate_thickness"), PtJson::Number(SlateThickness));
	Json.SetField(TEXT("apron_depth"), PtJson::Number(ApronDepth));
	Json.SetField(TEXT("leg_size"), PtJson::Number(LegSize));
	Json.SetField(TEXT("leg_inset"), PtJson::Number(LegInset));
	Json.SetField(TEXT("diamond_radius"), PtJson::Number(DiamondRadius));
	Json.SetField(TEXT("cloth"), PtJson::Rgb(Cloth));
	Json.SetField(TEXT("rail"), PtJson::Rgb(Rail));
	Json.SetField(TEXT("diamond"), PtJson::Rgb(Diamond));
}

bool FPtCaromTable::FromJson(const FJsonObject& Json, FPtCaromTable& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Vec2List(TEXT("cushion_profile"), Out.CushionProfile);
	Read.Number(TEXT("rail_width"), Out.RailWidth);
	Read.Number(TEXT("rail_top"), Out.RailTop);
	Read.Number(TEXT("slate_thickness"), Out.SlateThickness);
	Read.Number(TEXT("apron_depth"), Out.ApronDepth);
	Read.Number(TEXT("leg_size"), Out.LegSize);
	Read.Number(TEXT("leg_inset"), Out.LegInset);
	Read.Number(TEXT("diamond_radius"), Out.DiamondRadius);
	Read.Rgb(TEXT("cloth"), Out.Cloth);
	Read.Rgb(TEXT("rail"), Out.Rail);
	Read.Rgb(TEXT("diamond"), Out.Diamond);
	return Read.Finish(OutError);
}

void FPtTableGeometry::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("table_type"), PtJson::String(TableType));
	Json.SetField(TEXT("model"), PtJson::OptionalString(Model));
	Json.SetField(TEXT("w"), PtJson::Number(W));
	Json.SetField(TEXT("l"), PtJson::Number(L));
	Json.SetField(TEXT("height"), PtJson::Number(Height));
	Json.SetField(TEXT("lights_height"), PtJson::Number(LightsHeight));
	Json.SetField(TEXT("box"), PtJson::Object(Box));
	Json.SetField(TEXT("cushions"), PtJson::Object(Cushions));
	Json.SetField(TEXT("pockets"), PtJson::Objects(Pockets));
	if (CushionWidth.IsSet())
	{
		Json.SetField(TEXT("cushion_width"), PtJson::Number(CushionWidth.GetValue()));
	}
	if (CushionHeight.IsSet())
	{
		Json.SetField(TEXT("cushion_height"), PtJson::Number(CushionHeight.GetValue()));
	}
	if (Diamonds.IsSet())
	{
		Json.SetField(TEXT("diamonds"), PtJson::Object(Diamonds.GetValue()));
	}
	if (Carom.IsSet())
	{
		Json.SetField(TEXT("carom"), PtJson::Object(Carom.GetValue()));
	}
}

bool FPtTableGeometry::FromJson(const FJsonObject& Json, FPtTableGeometry& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("table_type"), Out.TableType);
	Read.OptionalString(TEXT("model"), Out.Model);
	Read.Number(TEXT("w"), Out.W);
	Read.Number(TEXT("l"), Out.L);
	Read.Number(TEXT("height"), Out.Height);
	Read.Number(TEXT("lights_height"), Out.LightsHeight);
	Read.Object(TEXT("box"), Out.Box);
	Read.Object(TEXT("cushions"), Out.Cushions);
	Read.Objects(TEXT("pockets"), Out.Pockets);
	Read.OptionalNumber(TEXT("cushion_width"), Out.CushionWidth);
	Read.OptionalNumber(TEXT("cushion_height"), Out.CushionHeight);
	Read.OptionalObject(TEXT("diamonds"), Out.Diamonds);
	Read.OptionalObject(TEXT("carom"), Out.Carom);
	return Read.Finish(OutError);
}

void FPtCamera::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("position"), PtJson::Vec3(Position));
	Json.SetField(TEXT("look_at"), PtJson::Vec3(LookAt));
	if (Up.IsSet())
	{
		Json.SetField(TEXT("up"), PtJson::Vec3(Up.GetValue()));
	}
	if (Fov.IsSet())
	{
		Json.SetField(TEXT("fov"), PtJson::Number(Fov.GetValue()));
	}
}

bool FPtCamera::FromJson(const FJsonObject& Json, FPtCamera& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Vec3(TEXT("position"), Out.Position);
	Read.Vec3(TEXT("look_at"), Out.LookAt);
	Read.OptionalVec3(TEXT("up"), Out.Up);
	Read.OptionalNumber(TEXT("fov"), Out.Fov);
	return Read.Finish(OutError);
}

void FPtShotHeader::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("index"), PtJson::Integer(Index));
	Json.SetField(TEXT("dt"), PtJson::Number(Dt));
	Json.SetField(TEXT("duration"), PtJson::Number(Duration));
	Json.SetField(TEXT("events"), PtJson::Objects(Events));
	if (Table.IsSet())
	{
		Json.SetField(TEXT("table"), PtJson::Object(Table.GetValue()));
	}
	if (Balls.IsSet())
	{
		Json.SetField(TEXT("balls"), PtJson::Objects(Balls.GetValue()));
	}
}

bool FPtShotHeader::FromJson(const FJsonObject& Json, FPtShotHeader& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Integer(TEXT("index"), Out.Index);
	Read.Number(TEXT("dt"), Out.Dt);
	Read.Number(TEXT("duration"), Out.Duration);
	Read.Objects(TEXT("events"), Out.Events);
	Read.OptionalObject(TEXT("table"), Out.Table);
	Read.OptionalObjects(TEXT("balls"), Out.Balls);
	return Read.Finish(OutError);
}

void FPtGameDefaults::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("table_name"), PtJson::String(TableName));
	Json.SetField(TEXT("ball_set"), PtJson::OptionalString(BallSet));
	Json.SetField(TEXT("ball_radius"), PtJson::Number(BallRadius));
}

bool FPtGameDefaults::FromJson(const FJsonObject& Json, FPtGameDefaults& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("table_name"), Out.TableName);
	Read.OptionalString(TEXT("ball_set"), Out.BallSet);
	Read.Number(TEXT("ball_radius"), Out.BallRadius);
	return Read.Finish(OutError);
}

void FPtSettings::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("enforce_rules"), PtJson::Bool(bEnforceRules));
	Json.SetField(TEXT("three_dimensional"), PtJson::Bool(bThreeDimensional));
	Json.SetField(TEXT("cue_collision"), PtJson::Bool(bCueCollision));
}

bool FPtSettings::FromJson(const FJsonObject& Json, FPtSettings& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Bool(TEXT("enforce_rules"), Out.bEnforceRules);
	Read.Bool(TEXT("three_dimensional"), Out.bThreeDimensional);
	Read.Bool(TEXT("cue_collision"), Out.bCueCollision);
	return Read.Finish(OutError);
}

void FPtCue::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("V0"), PtJson::Number(V0));
	Json.SetField(TEXT("phi"), PtJson::Number(Phi));
	Json.SetField(TEXT("theta"), PtJson::Number(Theta));
	Json.SetField(TEXT("a"), PtJson::Number(A));
	Json.SetField(TEXT("b"), PtJson::Number(B));
	Json.SetField(TEXT("cue_ball"), PtJson::OptionalString(CueBall));
}

bool FPtCue::FromJson(const FJsonObject& Json, FPtCue& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Number(TEXT("V0"), Out.V0);
	Read.Number(TEXT("phi"), Out.Phi);
	Read.Number(TEXT("theta"), Out.Theta);
	Read.Number(TEXT("a"), Out.A);
	Read.Number(TEXT("b"), Out.B);
	Read.OptionalString(TEXT("cue_ball"), Out.CueBall);
	return Read.Finish(OutError);
}

void FPtShotResult::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("player"), PtJson::String(Player));
	Json.SetField(TEXT("legal"), PtJson::Bool(bLegal));
	Json.SetField(TEXT("reason"), PtJson::String(Reason));
	Json.SetField(TEXT("turn_over"), PtJson::Bool(bTurnOver));
	Json.SetField(TEXT("game_over"), PtJson::Bool(bGameOver));
	Json.SetField(TEXT("winner"), PtJson::OptionalString(Winner));
	Json.SetField(TEXT("score"), PtJson::NumberMap(Score));
	Json.SetField(TEXT("potted"), PtJson::Strings(Potted));
	Json.SetField(TEXT("next_player"), PtJson::Integer(NextPlayer));
}

bool FPtShotResult::FromJson(const FJsonObject& Json, FPtShotResult& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("player"), Out.Player);
	Read.Bool(TEXT("legal"), Out.bLegal);
	Read.String(TEXT("reason"), Out.Reason);
	Read.Bool(TEXT("turn_over"), Out.bTurnOver);
	Read.Bool(TEXT("game_over"), Out.bGameOver);
	Read.OptionalString(TEXT("winner"), Out.Winner);
	Read.NumberMap(TEXT("score"), Out.Score);
	Read.Strings(TEXT("potted"), Out.Potted);
	Read.Integer(TEXT("next_player"), Out.NextPlayer);
	return Read.Finish(OutError);
}

// ---------------------------------------------------------------------------------
// Messages

void FPtHello::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("protocol"), PtJson::Integer(Protocol));
	Json.SetField(TEXT("mode"), PtJson::String(Mode));
	if (Client.IsSet())
	{
		Json.SetField(TEXT("client"), PtJson::String(Client.GetValue()));
	}
	if (Session.IsSet())
	{
		Json.SetField(TEXT("session"), PtJson::String(Session.GetValue()));
	}
}

bool FPtHello::FromJson(const FJsonObject& Json, FPtHello& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Integer(TEXT("protocol"), Out.Protocol);
	Read.String(TEXT("mode"), Out.Mode);
	Read.OptionalString(TEXT("client"), Out.Client);
	Read.OptionalString(TEXT("session"), Out.Session);
	return Read.Finish(OutError);
}

void FPtWelcome::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("protocol"), PtJson::Integer(Protocol));
	Json.SetField(TEXT("pooltool_version"), PtJson::String(PooltoolVersion));
	Json.SetField(TEXT("ptserver_version"), PtJson::String(PtserverVersion));
	Json.SetField(TEXT("mode"), PtJson::String(Mode));
	Json.SetField(TEXT("ready"), PtJson::Bool(bReady));
	Json.SetField(TEXT("game_types"), PtJson::Strings(GameTypes));
	Json.SetField(TEXT("tables"), PtJson::Strings(Tables));
	Json.SetField(TEXT("table"), PtJson::OptionalObject(Table));
	Json.SetField(TEXT("ball_set"), PtJson::OptionalString(BallSet));
	Json.SetField(TEXT("ball_radius"), BallRadius.IsSet() ? PtJson::Number(BallRadius.GetValue()) : PtJson::Null());
	if (TableGeometries.IsSet())
	{
		Json.SetField(TEXT("table_geometries"), PtJson::ObjectMap(TableGeometries.GetValue()));
	}
	if (GameDefaults.IsSet())
	{
		Json.SetField(TEXT("game_defaults"), PtJson::ObjectMap(GameDefaults.GetValue()));
	}
	if (bHasSession || Session.IsSet())
	{
		Json.SetField(TEXT("session"), PtJson::OptionalString(Session));
	}
	if (Resumed.IsSet())
	{
		Json.SetField(TEXT("resumed"), PtJson::Bool(Resumed.GetValue()));
	}
}

bool FPtWelcome::FromJson(const FJsonObject& Json, FPtWelcome& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Integer(TEXT("protocol"), Out.Protocol);
	Read.String(TEXT("pooltool_version"), Out.PooltoolVersion);
	Read.String(TEXT("ptserver_version"), Out.PtserverVersion);
	Read.String(TEXT("mode"), Out.Mode);
	Read.Bool(TEXT("ready"), Out.bReady);
	Read.Strings(TEXT("game_types"), Out.GameTypes);
	Read.Strings(TEXT("tables"), Out.Tables);
	Read.OptionalObject(TEXT("table"), Out.Table);
	Read.OptionalString(TEXT("ball_set"), Out.BallSet);
	Read.OptionalNumber(TEXT("ball_radius"), Out.BallRadius);
	Read.OptionalObjectMap(TEXT("table_geometries"), Out.TableGeometries);
	Read.OptionalObjectMap(TEXT("game_defaults"), Out.GameDefaults);
	Out.bHasSession = Read.Has(TEXT("session"));
	Read.OptionalString(TEXT("session"), Out.Session);
	Read.OptionalBool(TEXT("resumed"), Out.Resumed);
	return Read.Finish(OutError);
}

void FPtReady::ToJson(FJsonObject& /*Json*/) const
{
}

bool FPtReady::FromJson(const FJsonObject& /*Json*/, FPtReady& /*Out*/, FString& /*OutError*/)
{
	return true;
}

void FPtNewGame::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("game_type"), PtJson::String(GameType));
	Json.SetField(TEXT("table"), PtJson::OptionalString(Table));
	Json.SetField(TEXT("players"), Players.IsSet() ? PtJson::Objects(Players.GetValue()) : PtJson::Null());
	Json.SetField(TEXT("enforce_rules"), PtJson::Bool(bEnforceRules));
	Json.SetField(TEXT("three_dimensional"), PtJson::Bool(bThreeDimensional));
	Json.SetField(TEXT("cue_collision"), PtJson::Bool(bCueCollision));
}

bool FPtNewGame::FromJson(const FJsonObject& Json, FPtNewGame& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("game_type"), Out.GameType);
	Read.OptionalString(TEXT("table"), Out.Table);
	Read.OptionalObjects(TEXT("players"), Out.Players);
	Out.bEnforceRules = false;
	Out.bThreeDimensional = false;
	Out.bCueCollision = true;
	Read.OptionalBool(TEXT("enforce_rules"), Out.bEnforceRules);
	Read.OptionalBool(TEXT("three_dimensional"), Out.bThreeDimensional);
	Read.OptionalBool(TEXT("cue_collision"), Out.bCueCollision);
	return Read.Finish(OutError);
}

void FPtState::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("game_type"), PtJson::String(GameType));
	Json.SetField(TEXT("table_name"), PtJson::String(TableName));
	if (Table.IsSet())
	{
		Json.SetField(TEXT("table"), PtJson::Object(Table.GetValue()));
	}
	Json.SetField(TEXT("ball_set"), PtJson::OptionalString(BallSet));
	Json.SetField(TEXT("ball_radius"), PtJson::Number(BallRadius));
	Json.SetField(TEXT("settings"), PtJson::Object(Settings));
	Json.SetField(TEXT("players"), PtJson::Objects(Players));
	Json.SetField(TEXT("active_player"), PtJson::Integer(ActivePlayer));
	Json.SetField(TEXT("scores"), PtJson::NumberMap(Scores));
	Json.SetField(TEXT("shot_number"), PtJson::Integer(ShotNumber));
	Json.SetField(TEXT("inning"), PtJson::Integer(Inning));
	Json.SetField(TEXT("balls"), PtJson::Objects(Balls));
	Json.SetField(TEXT("cue_ball"), PtJson::String(CueBall));
	Json.SetField(TEXT("ball_in_hand"), PtJson::String(BallInHand));
	Json.SetField(TEXT("movable"), Movable.IsSet() ? PtJson::Strings(Movable.GetValue()) : PtJson::Null());
	Json.SetField(TEXT("cueable"), Cueable.IsSet() ? PtJson::Strings(Cueable.GetValue()) : PtJson::Null());
	Json.SetField(TEXT("legal_targets"), PtJson::Strings(LegalTargets));
	Json.SetField(TEXT("call_shot"), PtJson::Bool(bCallShot));
	Json.SetField(TEXT("ball_call"), PtJson::OptionalString(BallCall));
	Json.SetField(TEXT("pocket_call"), PtJson::OptionalString(PocketCall));
	Json.SetField(TEXT("game_over"), PtJson::Bool(bGameOver));
	Json.SetField(TEXT("winner"), PtJson::OptionalString(Winner));
	Json.SetField(TEXT("log"), PtJson::Strings(Log));
	if (Session.IsSet())
	{
		Json.SetField(TEXT("session"), PtJson::String(Session.GetValue()));
	}
	if (Resumed.IsSet())
	{
		Json.SetField(TEXT("resumed"), PtJson::Bool(Resumed.GetValue()));
	}
}

bool FPtState::FromJson(const FJsonObject& Json, FPtState& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("game_type"), Out.GameType);
	Read.String(TEXT("table_name"), Out.TableName);
	Read.OptionalObject(TEXT("table"), Out.Table);
	Read.OptionalString(TEXT("ball_set"), Out.BallSet);
	Read.Number(TEXT("ball_radius"), Out.BallRadius);
	Read.Object(TEXT("settings"), Out.Settings);
	Read.Objects(TEXT("players"), Out.Players);
	Read.Integer(TEXT("active_player"), Out.ActivePlayer);
	Read.NumberMap(TEXT("scores"), Out.Scores);
	Read.Integer(TEXT("shot_number"), Out.ShotNumber);
	Read.Integer(TEXT("inning"), Out.Inning);
	Read.Objects(TEXT("balls"), Out.Balls);
	Read.String(TEXT("cue_ball"), Out.CueBall);
	Read.String(TEXT("ball_in_hand"), Out.BallInHand);
	Read.OptionalStrings(TEXT("movable"), Out.Movable);
	Read.OptionalStrings(TEXT("cueable"), Out.Cueable);
	Read.Strings(TEXT("legal_targets"), Out.LegalTargets);
	Read.Bool(TEXT("call_shot"), Out.bCallShot);
	Read.OptionalString(TEXT("ball_call"), Out.BallCall);
	Read.OptionalString(TEXT("pocket_call"), Out.PocketCall);
	Read.Bool(TEXT("game_over"), Out.bGameOver);
	Read.OptionalString(TEXT("winner"), Out.Winner);
	Read.Strings(TEXT("log"), Out.Log);
	Read.OptionalString(TEXT("session"), Out.Session);
	Read.OptionalBool(TEXT("resumed"), Out.Resumed);
	return Read.Finish(OutError);
}

void FPtPlaceCueBall::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("ball"), PtJson::OptionalString(Ball));
	Json.SetField(TEXT("pos"), PtJson::Vec2(Pos));
}

bool FPtPlaceCueBall::FromJson(const FJsonObject& Json, FPtPlaceCueBall& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.OptionalString(TEXT("ball"), Out.Ball);
	Read.Vec2(TEXT("pos"), Out.Pos);
	return Read.Finish(OutError);
}

void FPtPlaceCueBallAck::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("ok"), PtJson::Bool(bOk));
	Json.SetField(TEXT("reason"), PtJson::String(Reason));
	if (Pos.IsSet())
	{
		Json.SetField(TEXT("pos"), PtJson::Vec3(Pos.GetValue()));
	}
}

bool FPtPlaceCueBallAck::FromJson(const FJsonObject& Json, FPtPlaceCueBallAck& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Bool(TEXT("ok"), Out.bOk);
	Read.String(TEXT("reason"), Out.Reason);
	Read.OptionalVec3(TEXT("pos"), Out.Pos);
	return Read.Finish(OutError);
}

void FPtCallShot::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("ball"), PtJson::String(Ball));
	Json.SetField(TEXT("pocket"), PtJson::String(Pocket));
}

bool FPtCallShot::FromJson(const FJsonObject& Json, FPtCallShot& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("ball"), Out.Ball);
	Read.String(TEXT("pocket"), Out.Pocket);
	return Read.Finish(OutError);
}

void FPtCallShotAck::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("ok"), PtJson::Bool(bOk));
	Json.SetField(TEXT("reason"), PtJson::String(Reason));
}

bool FPtCallShotAck::FromJson(const FJsonObject& Json, FPtCallShotAck& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Bool(TEXT("ok"), Out.bOk);
	Read.String(TEXT("reason"), Out.Reason);
	return Read.Finish(OutError);
}

void FPtShoot::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("V0"), PtJson::Number(V0));
	Json.SetField(TEXT("phi"), PtJson::Number(Phi));
	Json.SetField(TEXT("theta"), PtJson::Number(Theta));
	Json.SetField(TEXT("a"), PtJson::Number(A));
	Json.SetField(TEXT("b"), PtJson::Number(B));
	Json.SetField(TEXT("cue_ball"), PtJson::OptionalString(CueBall));
}

bool FPtShoot::FromJson(const FJsonObject& Json, FPtShoot& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Number(TEXT("V0"), Out.V0);
	Read.Number(TEXT("phi"), Out.Phi);
	Read.Number(TEXT("theta"), Out.Theta);
	Read.Number(TEXT("a"), Out.A);
	Read.Number(TEXT("b"), Out.B);
	Read.OptionalString(TEXT("cue_ball"), Out.CueBall);
	return Read.Finish(OutError);
}

void FPtShot::ToJson(FJsonObject& Json) const
{
	Header.ToJson(Json);
	Json.SetField(TEXT("cue"), PtJson::Object(Cue));
	Json.SetField(TEXT("result"), PtJson::Object(Result));
	Json.SetField(TEXT("replay"), PtJson::Bool(bReplay));
}

bool FPtShot::FromJson(const FJsonObject& Json, FPtShot& Out, FString& OutError)
{
	if (!FPtShotHeader::FromJson(Json, Out.Header, OutError))
	{
		return false;
	}
	FPtJsonReader Read(Json);
	Read.Object(TEXT("cue"), Out.Cue);
	Read.Object(TEXT("result"), Out.Result);
	Read.Bool(TEXT("replay"), Out.bReplay);
	return Read.Finish(OutError);
}

void FPtReplay::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("shot_index"), PtJson::Integer(ShotIndex));
}

bool FPtReplay::FromJson(const FJsonObject& Json, FPtReplay& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Integer(TEXT("shot_index"), Out.ShotIndex);
	return Read.Finish(OutError);
}

void FPtShow::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("title"), PtJson::String(Title));
	Json.SetField(TEXT("camera"), PtJson::OptionalObject(Camera));
	Json.SetField(TEXT("parallel"), PtJson::Bool(bParallel));
	Json.SetField(TEXT("shots"), PtJson::Objects(Shots));
}

bool FPtShow::FromJson(const FJsonObject& Json, FPtShow& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("title"), Out.Title);
	Read.OptionalObject(TEXT("camera"), Out.Camera);
	Read.Bool(TEXT("parallel"), Out.bParallel);
	Read.Objects(TEXT("shots"), Out.Shots);
	return Read.Finish(OutError);
}

void FPtRenderFrames::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("shot"), PtJson::Object(Shot));
	Json.SetField(TEXT("width"), PtJson::Integer(Width));
	Json.SetField(TEXT("height"), PtJson::Integer(Height));
	Json.SetField(TEXT("fps"), PtJson::Number(Fps));
	Json.SetField(TEXT("camera"), PtJson::OptionalObject(Camera));
	Json.SetField(TEXT("gray"), PtJson::Bool(bGray));
	Json.SetField(TEXT("hud"), PtJson::Bool(bHud));
}

bool FPtRenderFrames::FromJson(const FJsonObject& Json, FPtRenderFrames& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Object(TEXT("shot"), Out.Shot);
	Read.Integer(TEXT("width"), Out.Width);
	Read.Integer(TEXT("height"), Out.Height);
	Read.Number(TEXT("fps"), Out.Fps);
	Read.OptionalObject(TEXT("camera"), Out.Camera);
	Read.Bool(TEXT("gray"), Out.bGray);
	Out.bHud = false;
	Read.OptionalBool(TEXT("hud"), Out.bHud);
	return Read.Finish(OutError);
}

void FPtFrames::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("count"), PtJson::Integer(Count));
}

bool FPtFrames::FromJson(const FJsonObject& Json, FPtFrames& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.Integer(TEXT("count"), Out.Count);
	return Read.Finish(OutError);
}

void FPtAck::ToJson(FJsonObject& /*Json*/) const
{
}

bool FPtAck::FromJson(const FJsonObject& /*Json*/, FPtAck& /*Out*/, FString& /*OutError*/)
{
	return true;
}

void FPtError::ToJson(FJsonObject& Json) const
{
	Json.SetField(TEXT("code"), PtJson::String(Code));
	Json.SetField(TEXT("message"), PtJson::String(Message));
}

bool FPtError::FromJson(const FJsonObject& Json, FPtError& Out, FString& OutError)
{
	FPtJsonReader Read(Json);
	Read.String(TEXT("code"), Out.Code);
	Read.String(TEXT("message"), Out.Message);
	return Read.Finish(OutError);
}

// ---------------------------------------------------------------------------------
// Whole messages

namespace PtProtocolDetail
{
	/** Whether every number in Value is finite (JSON has no NaN or infinity). */
	bool AllFinite(const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid())
		{
			return true;
		}
		switch (Value->Type)
		{
		case EJson::Number:
			return FMath::IsFinite(Value->AsNumber());
		case EJson::Array:
			for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
			{
				if (!AllFinite(Item))
				{
					return false;
				}
			}
			return true;
		case EJson::Object:
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Value->AsObject()->Values)
			{
				if (!AllFinite(Entry.Value))
				{
					return false;
				}
			}
			return true;
		default:
			return true;
		}
	}
}

namespace PtProtocol
{
	bool Parse(const FString& Text, FPtIncoming& Out, FString& OutError)
	{
		Out = FPtIncoming();
		TSharedPtr<FJsonValue> Root;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("not JSON: %s"), *Reader->GetErrorMessage());
			return false;
		}
		if (Root->Type != EJson::Object)
		{
			OutError = TEXT("a message must be a JSON object");
			return false;
		}
		Out.Json = Root->AsObject();
		return FPtEnvelope::FromJson(*Out.Json, Out.Envelope, OutError);
	}

	bool Serialize(const TSharedRef<FJsonObject>& Json, FString& OutText, FString& OutError)
	{
		OutText.Reset();
		if (!PtProtocolDetail::AllFinite(MakeShared<FJsonValueObject>(Json)))
		{
			OutError = TEXT("a number in the message is NaN or infinite");
			return false;
		}
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutText);
		if (!FJsonSerializer::Serialize(Json, Writer))
		{
			OutError = TEXT("the JSON writer failed");
			return false;
		}
		return true;
	}
}
