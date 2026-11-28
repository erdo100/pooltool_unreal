// Owner: C1 (link). The public API below is frozen for wave C (other packages call it).
//
// The one link of the running game: every package gets it here,
//   IPtLink& Link = UPtLinkSubsystem::Get(this)->GetLink();
// and never constructs a link itself. At startup (Initialize) it creates the link from
// the command line (PtLaunch): -PtMock gives FPtMockLink, otherwise the WebSocket link
// (PtCreateWebSocketLink, Link/PtWebSocketLink.h); then it connects with
// FPtLinkOptions::FromCommandLine(). In game mode without -PtServer that starts ptserver
// (python from -PtPython or PtRuntimePaths); in viewer and export mode it connects to
// -PtServer and the game quits when that connection closes. Deinitialize disconnects and
// stops a server the link started.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "PtLinkSubsystem.generated.h"

UCLASS()
class POOLTOOLUE_API UPtLinkSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** The subsystem of WorldContext's game instance, or null (editor without a game, tests). */
	static UPtLinkSubsystem* Get(const UObject* WorldContext);

	/** The link; always valid after Initialize. */
	IPtLink& GetLink() const;

	/** The link as a shared pointer (to keep it alive in a callback). */
	TSharedRef<IPtLink> GetLinkRef() const;

	/** Replace the link (tests, tools). The old one is disconnected. Does not connect the new one. */
	void SetLink(TSharedRef<IPtLink> NewLink);

	/** Whether the link is the mock (-PtMock, or no WebSocket link built yet). */
	bool IsMock() const;

	// USubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	TSharedPtr<IPtLink> Link;
	bool bMock = false;
};
