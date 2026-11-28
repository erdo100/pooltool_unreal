// Owner: C1 (link). Creates the mock for -PtMock, otherwise the WebSocket link, and connects it.

#include "Link/PtLinkSubsystem.h"

#include "Core/PtLog.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Link/PtWebSocketLink.h"
#include "Mock/PtMockLink.h"

UPtLinkSubsystem* UPtLinkSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext != nullptr ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;
	return GameInstance != nullptr ? GameInstance->GetSubsystem<UPtLinkSubsystem>() : nullptr;
}

IPtLink& UPtLinkSubsystem::GetLink() const
{
	check(Link.IsValid());
	return *Link;
}

TSharedRef<IPtLink> UPtLinkSubsystem::GetLinkRef() const
{
	check(Link.IsValid());
	return Link.ToSharedRef();
}

void UPtLinkSubsystem::SetLink(TSharedRef<IPtLink> NewLink)
{
	if (Link.IsValid() && Link != NewLink)
	{
		Link->Disconnect();
	}
	Link = NewLink;
	bMock = NewLink->GetName() == TEXT("mock");
}

bool UPtLinkSubsystem::IsMock() const
{
	return bMock;
}

void UPtLinkSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (!PtLaunch::UseMockLink())
	{
		Link = PtCreateWebSocketLink();
	}
	if (!Link.IsValid())
	{
		if (!PtLaunch::UseMockLink())
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Link] no WebSocket link could be built; using the mock link"));
		}
		TSharedRef<FPtMockLink> Mock = MakeShared<FPtMockLink>();
		Mock->SetAutoRequest(true);
		Link = Mock;
	}
	bMock = Link->GetName() == TEXT("mock");
	UE_LOG(LogPoolTool, Log, TEXT("[Link] %s link, mode %s"), *Link->GetName(), PtLaunch::ModeName(PtLaunch::GetMode()));
	Link->Connect(FPtLinkOptions::FromCommandLine());
}

void UPtLinkSubsystem::Deinitialize()
{
	if (Link.IsValid())
	{
		Link->Disconnect();
	}
	Link.Reset();
	Super::Deinitialize();
}
