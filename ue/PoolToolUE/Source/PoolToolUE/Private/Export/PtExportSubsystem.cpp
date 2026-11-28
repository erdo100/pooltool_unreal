// Owner: C14 (frame export). Stub by B1: answers with an error until C14 renders.

#include "Export/PtExportSubsystem.h"

#include "Link/PtLinkSubsystem.h"

void UPtExportSubsystem::RenderFrames(int64 RequestId, const FPtRenderFrames& /*Request*/, const FPtShotData& /*Shot*/)
{
	if (UPtLinkSubsystem* LinkSubsystem = UPtLinkSubsystem::Get(this))
	{
		LinkSubsystem->GetLink().AnswerError(RequestId, PtProtocol::ErrorCode::Internal, TEXT("frame export is not built yet (C14)"));
	}
}

bool UPtExportSubsystem::IsBusy() const
{
	return bBusy;
}
