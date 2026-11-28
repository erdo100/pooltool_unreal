// Owner: D4 (pocket drops and balls in the air). The basket under a pocket.
//
// A ball that drops into a pocket falls 8 cm (the pocket's depth) and comes to rest there.
// pooltool's pool model (seven_foot_showood) has a cup under every pocket, with a floor, so
// the ball is seen to sink into it. pooltool's snooker model (snooker_generic) has a floor
// under its four corner pockets but only a bare hole through the slate at the two middle
// ones: the ball would drop past the table into the room, and the room's floor shows through
// the pocket. For a pocket without a cup APtTableActor adds a basket (a dark open cylinder
// with a floor), built here from the pocket's centre, radius and depth. "Has a cup" is a
// fact about the model's meshes, checked against the glTF files by
// PoolToolUE.Pocket.PocketCups; PocketHasCup lists it per model and pocket.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Table/PtTableMesh.h"

namespace PtPocket
{
	/** Whether pooltool's model of this name already has a cup with a floor under this pocket. */
	bool PocketHasCup(const FString& Model, const FString& PocketId);

	/**
	 * The basket of one pocket in world centimetres: the inside of an open cylinder of the
	 * pocket's radius (a hair smaller, so that it does not fight the slate's hole), from just
	 * under the cloth down to BottomZ, with a floor. Normals point to the inside.
	 */
	void AddBasket(FPtMeshSection& Out, const FVector2D& Centre, double Radius, double TopZ, double BottomZ, int32 Segments = 32);

	/** Where a basket's floor lies for a pocket of this depth (metres): below the resting ball's centre by a ball radius. */
	double BasketBottomZ(double DepthMetres);

	/** The baskets of the geometry's pockets that have no cup in the model (empty: pool model, carom table). */
	FPtMeshSection MakeBaskets(const FPtTableGeometry& Geometry);
}
