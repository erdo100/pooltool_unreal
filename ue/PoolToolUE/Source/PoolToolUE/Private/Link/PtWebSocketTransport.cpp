// Owner: C1 (link).

#include "Link/PtWebSocketTransport.h"

#include "Core/PtLog.h"
#include "Core/PtProtocol.h"
#include "IWebSocket.h"
#include "WebSocketsModule.h"

FPtWebSocketTransport::~FPtWebSocketTransport()
{
	Close();
}

void FPtWebSocketTransport::Open(const FString& Url)
{
	check(!Socket.IsValid());
	bEnded = false;
	Partial.Reset();
	// No subprotocol: ptserver offers none. No extensions: the engine's libwebsockets
	// context registers none, so permessage-deflate is never negotiated (CONTRACT.md 2).
	// The client header tells ptserver that this is not a web page (PtProtocol::ClientHeader).
	const TMap<FString, FString> Headers = {{PtProtocol::ClientHeader, TEXT("PoolToolUE")}};
	Socket = FWebSocketsModule::Get().CreateWebSocket(Url, FString(), Headers);
	Socket->SetTextMessageMemoryLimit(static_cast<uint64>(PtProtocol::MaxMessageBytes));
	Socket->OnConnected().AddRaw(this, &FPtWebSocketTransport::HandleConnected);
	Socket->OnConnectionError().AddRaw(this, &FPtWebSocketTransport::HandleConnectionError);
	Socket->OnClosed().AddRaw(this, &FPtWebSocketTransport::HandleClosed);
	// Only the raw event (see the header): text and binary in the order received.
	Socket->OnRawMessage().AddRaw(this, &FPtWebSocketTransport::HandleRawMessage);
	Socket->Connect();
}

void FPtWebSocketTransport::SendText(const FString& Text)
{
	if (Socket.IsValid() && !bEnded)
	{
		Socket->Send(Text);
	}
}

void FPtWebSocketTransport::SendBinary(TConstArrayView<uint8> Data)
{
	if (Socket.IsValid() && !bEnded)
	{
		Socket->Send(Data.GetData(), static_cast<SIZE_T>(Data.Num()), true);
	}
}

void FPtWebSocketTransport::Unbind()
{
	if (Socket.IsValid())
	{
		Socket->OnConnected().RemoveAll(this);
		Socket->OnConnectionError().RemoveAll(this);
		Socket->OnClosed().RemoveAll(this);
		Socket->OnRawMessage().RemoveAll(this);
	}
}

void FPtWebSocketTransport::Close()
{
	if (!Socket.IsValid())
	{
		return;
	}
	Unbind();
	if (!bEnded)
	{
		// Queues the close frame; the WebSockets thread sends it without the game thread, and
		// the engine keeps the socket alive until it is done.
		Socket->Close();
	}
	bEnded = true;
	Socket.Reset();
	Partial.Empty();
}

void FPtWebSocketTransport::HandleConnected()
{
	if (OnOpened)
	{
		OnOpened();
	}
}

void FPtWebSocketTransport::HandleConnectionError(const FString& Error)
{
	bEnded = true;
	Unbind();
	if (OnClosed)
	{
		OnClosed(FString::Printf(TEXT("cannot connect: %s"), *Error));
	}
}

void FPtWebSocketTransport::HandleClosed(int32 StatusCode, const FString& Reason, bool bWasClean)
{
	bEnded = true;
	Unbind();
	if (OnClosed)
	{
		OnClosed(FString::Printf(TEXT("closed by the server (code %d%s%s%s)"), StatusCode, Reason.IsEmpty() ? TEXT("") : TEXT(", "), *Reason,
			bWasClean ? TEXT("") : TEXT(", not clean")));
	}
}

void FPtWebSocketTransport::HandleRawMessage(const void* Data, SIZE_T Size, SIZE_T BytesRemaining)
{
	if (bEnded)
	{
		return;
	}
	if (Size > 0)
	{
		const int64 Limit = MaxMessageBytes > 0 ? MaxMessageBytes : PtProtocol::MaxMessageBytes;
		if (static_cast<int64>(Partial.Num()) + static_cast<int64>(Size) > Limit)
		{
			UE_LOG(LogPoolTool, Error, TEXT("[Link] a message exceeds %lld bytes; closing the connection"), Limit);
			const TFunction<void(const FString&)> Closed = OnClosed;
			Close();
			bEnded = true; // also without a socket (Close returns at once then)
			Partial.Empty();
			if (Closed)
			{
				Closed(TEXT("a message was too large"));
			}
			return;
		}
		Partial.Append(static_cast<const uint8*>(Data), static_cast<int32>(Size));
	}
	if (BytesRemaining == 0)
	{
		TArray<uint8> Message = MoveTemp(Partial);
		Partial.Reset();
		if (OnMessage)
		{
			OnMessage(MoveTemp(Message));
		}
	}
}
