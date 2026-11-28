// Owner: C1 (link). Fakes of the link's two seams for the headless tests: a transport that
// records what the link sends and plays the server's messages, and a server process that
// "starts" at once and reports a port. Built from ue/fixtures (the recorded protocol
// samples and the golden shots), so the messages are the server's own.

#pragma once

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Link/PtLinkTransport.h"
#include "Link/PtWebSocketLink.h"

namespace PtLinkTest
{
	class FFakeTransport;
	class FFakeServer;

	/** What the fakes share with the test. */
	struct FFakeNet
	{
		/** The newest transport, while it exists. */
		FFakeTransport* Transport = nullptr;
		int32 TransportsMade = 0;
		TArray<FString> Urls;
		/** Every message the link sent, in order: text, or binary (then Texts has an empty entry). */
		TArray<FString> Texts;
		TArray<bool> IsBinary;
		TArray<TArray<uint8>> Binaries;

		/** The newest server, while it exists. */
		FFakeServer* Server = nullptr;
		int32 ServersStarted = 0;
		TArray<FPtServerLaunch> Launches;
		int32 Port = 50123;
		bool bFailStart = false;
		/** The server runs but never prints its port line. */
		bool bWithholdPort = false;
		/** The server exits at once, before its port line. */
		bool bExitAtOnce = false;
		int32 Stops = 0;
		int32 Kills = 0;
	};

	class FFakeTransport : public IPtLinkTransport
	{
	public:
		explicit FFakeTransport(TSharedRef<FFakeNet> InNet);
		virtual ~FFakeTransport() override;

		virtual void Open(const FString& Url) override;
		virtual void SendText(const FString& Text) override;
		virtual void SendBinary(TConstArrayView<uint8> Data) override;
		virtual void Close() override { bClosed = true; }

		/** The server accepted the connection. */
		void Accept();
		/** The server sends a text message. */
		void Receive(const FString& Text);
		void Receive(const TSharedRef<FJsonObject>& Json);
		/** The server sends a binary message. */
		void ReceiveBinary(const TArray<uint8>& Data);
		/** The connection breaks. */
		void Drop(const FString& Why = TEXT("fake: dropped"));

		bool IsClosed() const { return bClosed; }

	private:
		TSharedRef<FFakeNet> Net;
		bool bClosed = false;
	};

	class FFakeServer : public IPtServerProcess
	{
	public:
		explicit FFakeServer(TSharedRef<FFakeNet> InNet);
		virtual ~FFakeServer() override;

		virtual bool Start(const FPtServerLaunch& Launch, FString& OutError) override;
		virtual TOptional<int32> PollPort() override;
		virtual bool IsRunning() override { return bRunning; }
		virtual TOptional<int32> GetExitCode() override;
		virtual FString GetOutputTail() const override { return TEXT("fake: last words"); }
		virtual uint32 GetProcessId() const override { return 4242; }
		virtual void Stop(double GraceSeconds) override;
		virtual void Kill() override;

		/** The process ends (as --once does when its client leaves, or a crash). */
		void End() { bRunning = false; }

	private:
		TSharedRef<FFakeNet> Net;
		bool bRunning = false;
	};

	/** The JSON text of a message. */
	FString ToText(const TSharedRef<FJsonObject>& Json);

	/** The Nth recorded protocol sample of this kind (ue/fixtures/protocol/messages.txt), parsed. */
	bool Sample(const FString& Kind, int32 Nth, FPtIncoming& Out);

	/** The Nth sample of this kind read as TBody. */
	template <class TBody>
	bool SampleBody(const FString& Kind, int32 Nth, TBody& Out)
	{
		FPtIncoming Incoming;
		FString Error;
		return Sample(Kind, Nth, Incoming) && PtProtocol::ReadBody(Incoming, Out, Error);
	}

	/** A golden shot: its shot message and trajectory frame. */
	bool GoldenShot(const FString& Name, FPtShot& OutShot, TArray<uint8>& OutFrame);

	/** The last text message the link sent, parsed; null if none. */
	TSharedPtr<FJsonObject> LastSent(const FFakeNet& Net);

	/** A link wired to the fakes, with every event recorded in order. */
	struct FHarness
	{
		explicit FHarness(EPtMode Mode, bool bWithServerUrl = false);
		~FHarness();

		FFakeTransport& Transport() const;
		FFakeServer& Server() const;

		/** Connect, open and welcome (the game sample, ready as given). False if any step failed. */
		bool ConnectThrough(FAutomationTestBase& Test, bool bReady);

		TSharedRef<FFakeNet> Net = MakeShared<FFakeNet>();
		FPtLinkOptions Options;
		/** "status:<n>", "ready", "state", "error:<code>", "show:<id>", "render:<id>", "reply:<what>", "quit". */
		TArray<FString> Events;
		TArray<EPtLinkStatus> Statuses;
		TArray<FPtState> States;
		TArray<FPtError> Errors;
		int32 Quits = 0;
		/** Declared last, so it is destroyed first (its lambdas point at the members above). */
		TSharedRef<FPtWebSocketLink> Link = MakeShared<FPtWebSocketLink>();
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
