// Owner: D4 (pocket drops and balls in the air). Where a ball's contact shadow lies.
//
// A ball that rolls on the cloth sits in its own small shadow; a ball in the air (a jump
// shot, a ball that left the table) shows its height by a shadow that stays on the cloth
// (or on the floor) under it, grows a little and fades as the ball rises. The shadow is a
// flat disc (APtBallActor's ContactShadow component); this file decides where it lies, how
// big it is and how dark. Pure functions on the table geometry, so they are tested without
// a world.
//
// The surface under a ball is one of:
//   - the cloth (inside the playing surface, outside the pockets),
//   - the floor (outside the table's outer box, over the floor),
//   - none (over a rail or an apron, in a pocket, below the cloth): no shadow.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"

namespace PtPocket
{
	/** One pocket opening in world centimetres. */
	struct FPocketDisc
	{
		FVector2D Centre = FVector2D::ZeroVector;
		double Radius = 0.0;
	};

	/** What lies under the balls of a table, in world centimetres (the frame of WAVE_C.md section 4). */
	struct FShadowScene
	{
		bool bValid = false;
		/** The playing surface (Unreal X = pooltool y, Y = pooltool x). */
		FBox2D Surface = FBox2D(ForceInit);
		/** The table's outer box: the floor shows outside of it. */
		FBox2D Outer = FBox2D(ForceInit);
		double ClothZ = 0.0;
		double FloorZ = 0.0;
		TArray<FPocketDisc> Pockets;
	};

	/** Where and how the shadow of one ball is drawn. */
	struct FContactShadow
	{
		bool bVisible = false;
		/** The centre of the disc, in world centimetres, a hair above the surface. */
		FVector Location = FVector::ZeroVector;
		/** The disc's radius in centimetres. */
		double Radius = 0.0;
		/** Opacity at the centre, 0 to 1. */
		float Strength = 0.0f;
		/** Height of the ball's lowest point above the surface, centimetres. */
		double Height = 0.0;
		bool bOnFloor = false;
	};

	/** The shadow surfaces of a table (a carom table has no pockets). */
	FShadowScene MakeShadowScene(const FPtTableGeometry& Geometry);

	/** The shadow of a ball with this centre (world cm) and radius (cm). */
	FContactShadow ComputeContactShadow(const FShadowScene& Scene, const FVector& Centre, double Radius);

	/** How far above its surface the shadow disc lies, centimetres (against z fighting). */
	constexpr double ShadowLift = 0.04;
}
