// Owner: C8 (input and stroke). Stub by B1.

#include "Input/PtInputSubsystem.h"

void UPtInputSubsystem::SetInputMode(EPtInputMode InMode)
{
	Mode = InMode;
}

EPtInputMode UPtInputSubsystem::GetInputMode() const
{
	return Mode;
}

const FPtStroke& UPtInputSubsystem::GetStroke() const
{
	return Stroke;
}

void UPtInputSubsystem::SetStroke(const FPtStroke& InStroke)
{
	Stroke = InStroke;
	OnStrokeChanged.Broadcast(Stroke);
}

bool UPtInputSubsystem::GetPointerOnCloth(FVector& OutWorldPoint) const
{
	OutWorldPoint = FVector::ZeroVector;
	return false;
}
