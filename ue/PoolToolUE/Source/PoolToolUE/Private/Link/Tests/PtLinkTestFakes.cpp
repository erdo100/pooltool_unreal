// Owner: C1 (link).

#include "Link/Tests/PtLinkTestFakes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace PtLinkTest
{
	FFakeTransport::FFakeTransport(TSharedRef<FFakeNet> InNet)
		: Net(InNet)
	{
		Net->Transport = this;
		++Net->TransportsMade;
	}

	FFakeTransport::~FFakeTransport()
	{
		if (Net->Transport == this)
		{
			Net->Transport = nullptr;
		}
	}

	void FFakeTransport::Open(const FString& Url)
	{
		Net->Urls.Add(Url);
	}

	void FFakeTransport::SendText(const FString& Text)
	{
		if (!bClosed)
		{
			Net->Texts.Add(Text);
			Net->IsBinary.Add(false);
			Net->Binaries.AddDefaulted();
		}
	}

	void FFakeTransport::SendBinary(TConstArrayView<uint8> Data)
	{
		if (!bClosed)
		{
			Net->Texts.AddDefaulted();
			Net->IsBinary.Add(true);
			Net->Binaries.Emplace(Data);
		}
	}

	void FFakeTransport::Accept()
	{
		if (!bClosed && OnOpened)
		{
			OnOpened();
		}
	}

	void FFakeTransport::Receive(const FString& Text)
	{
		if (!bClosed && OnMessage)
		{
			const FTCHARToUTF8 Utf8(*Text);
			TArray<uint8> Bytes(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			OnMessage(MoveTemp(Bytes));
		}
	}

	void FFakeTransport::Receive(const TSharedRef<FJsonObject>& Json)
	{
		Receive(ToText(Json));
	}

	void FFakeTransport::ReceiveBinary(const TArray<uint8>& Data)
	{
		if (!bClosed && OnMessage)
		{
			TArray<uint8> Copy = Data;
			OnMessage(MoveTemp(Copy));
		}
	}

	void FFakeTransport::Drop(const FString& Why)
	{
		if (!bClosed)
		{
			bClosed = true;
			if (OnClosed)
			{
				OnClosed(Why);
			}
		}
	}

	FFakeServer::FFakeServer(TSharedRef<FFakeNet> InNet)
		: Net(InNet)
	{
		Net->Server = this;
	}

	FFakeServer::~FFakeServer()
	{
		if (Net->Server == this)
		{
			Net->Server = nullptr;
		}
	}

	bool FFakeServer::Start(const FPtServerLaunch& Launch, FString& OutError)
	{
		Net->Launches.Add(Launch);
		if (Net->bFailStart)
		{
			OutError = TEXT("fake: the server cannot start");
			return false;
		}
		++Net->ServersStarted;
		bRunning = !Net->bExitAtOnce;
		return true;
	}

	TOptional<int32> FFakeServer::PollPort()
	{
		if (Net->bWithholdPort || Net->bExitAtOnce)
		{
			return {};
		}
		return Net->Port;
	}

	TOptional<int32> FFakeServer::GetExitCode()
	{
		return bRunning ? TOptional<int32>() : TOptional<int32>(3);
	}

	void FFakeServer::Stop(double /*GraceSeconds*/)
	{
		++Net->Stops;
		bRunning = false;
	}

	void FFakeServer::Kill()
	{
		if (bRunning)
		{
			++Net->Kills;
		}
		bRunning = false;
	}

	FString ToText(const TSharedRef<FJsonObject>& Json)
	{
		FString Text;
		FString Error;
		verify(PtProtocol::Serialize(Json, Text, Error));
		return Text;
	}

	bool Sample(const FString& Kind, int32 Nth, FPtIncoming& Out)
	{
		TArray<TPair<FString, FString>> Samples;
		if (!PtTest::ReadProtocolSamples(Samples))
		{
			return false;
		}
		int32 Seen = 0;
		for (const TPair<FString, FString>& Entry : Samples)
		{
			if (Entry.Key == Kind && Seen++ == Nth)
			{
				FString Error;
				return PtProtocol::Parse(Entry.Value, Out, Error);
			}
		}
		return false;
	}

	bool GoldenShot(const FString& Name, FPtShot& OutShot, TArray<uint8>& OutFrame)
	{
		FString Text;
		FPtIncoming Incoming;
		FString Error;
		return PtTest::ReadText(PtTest::FixtureDir() + Name + TEXT(".json"), Text) && PtTest::ReadBytes(PtTest::FixtureDir() + Name + TEXT(".pttr"), OutFrame) &&
			PtProtocol::Parse(Text, Incoming, Error) && PtProtocol::ReadBody(Incoming, OutShot, Error);
	}

	TSharedPtr<FJsonObject> LastSent(const FFakeNet& Net)
	{
		for (int32 Index = Net.Texts.Num() - 1; Index >= 0; --Index)
		{
			if (!Net.IsBinary[Index])
			{
				TSharedPtr<FJsonObject> Json;
				FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Net.Texts[Index]), Json);
				return Json;
			}
		}
		return nullptr;
	}

	FHarness::FHarness(EPtMode Mode, bool bWithServerUrl)
	{
		Options.Mode = Mode;
		if (bWithServerUrl)
		{
			Options.ServerUrl = FString(TEXT("ws://127.0.0.1:50999"));
		}
		TSharedRef<FFakeNet> SharedNet = Net;
		Link->SetTransportFactory([SharedNet]() -> TUniquePtr<IPtLinkTransport> { return MakeUnique<FFakeTransport>(SharedNet); });
		Link->SetServerFactory([SharedNet]() -> TUniquePtr<IPtServerProcess> { return MakeUnique<FFakeServer>(SharedNet); });
		FPtServerLaunch Launch;
		Launch.Python = TEXT("fake-python");
		Launch.LogFile = TEXT("fake.log");
		Link->SetServerLaunch(Launch);
		Link->SetRecoveryDelay(0.0);
		Link->SetQuitHandler([this] { ++Quits; Events.Add(TEXT("quit")); });
		Link->OnStatusChanged.AddLambda([this](EPtLinkStatus Status)
		{
			Statuses.Add(Status);
			Events.Add(FString::Printf(TEXT("status:%d"), static_cast<int32>(Status)));
		});
		Link->OnServerReady.AddLambda([this] { Events.Add(TEXT("ready")); });
		Link->OnState.AddLambda([this](const FPtState& State)
		{
			States.Add(State);
			Events.Add(TEXT("state"));
		});
		Link->OnError.AddLambda([this](const FPtError& Error)
		{
			Errors.Add(Error);
			Events.Add(TEXT("error:") + Error.Code);
		});
		Link->OnShowRequest.AddLambda([this](int64 Id, const FPtShow&, const TArray<FPtShotData>&) { Events.Add(FString::Printf(TEXT("show:%lld"), Id)); });
		Link->OnRenderFramesRequest.AddLambda([this](int64 Id, const FPtRenderFrames&, const FPtShotData&) { Events.Add(FString::Printf(TEXT("render:%lld"), Id)); });
	}

	FHarness::~FHarness()
	{
		Link->OnStatusChanged.Clear();
		Link->OnServerReady.Clear();
		Link->OnState.Clear();
		Link->OnError.Clear();
		Link->OnShowRequest.Clear();
		Link->OnRenderFramesRequest.Clear();
		Link->SetQuitHandler([] {});
	}

	FFakeTransport& FHarness::Transport() const
	{
		check(Net->Transport != nullptr);
		return *Net->Transport;
	}

	FFakeServer& FHarness::Server() const
	{
		check(Net->Server != nullptr);
		return *Net->Server;
	}

	bool FHarness::ConnectThrough(FAutomationTestBase& Test, bool bReady)
	{
		Link->Connect(Options);
		Link->Tick(); // the fake server's port line, then the transport opens
		if (!Test.TestTrue(TEXT("a transport was opened"), Net->Transport != nullptr))
		{
			return false;
		}
		Transport().Accept();
		FPtWelcome Welcome;
		if (!Test.TestTrue(TEXT("welcome sample"), SampleBody(TEXT("welcome"), 0, Welcome)))
		{
			return false;
		}
		Welcome.bReady = bReady;
		Welcome.Mode = PtLaunch::ModeName(Options.Mode);
		Transport().Receive(PtProtocol::BuildAnswer(Welcome, 1));
		return Test.TestEqual(TEXT("connected"), Link->GetStatus(), EPtLinkStatus::Connected);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
