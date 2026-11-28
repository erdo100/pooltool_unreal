// Owner: C1 (link). IPtLinkTransport over the engine's WebSockets module.
//
// Why raw frames: the engine's libwebsockets client queues text messages, raw frames and
// binary fragments in three separate queues and drains them one after the other on the
// game thread, so a text message received after a binary one would be delivered first,
// and the protocol's order ("shot", its frame, then "state") would break. Only the raw
// frame event is bound: it carries every frame, text and binary, in the order received,
// in chunks of up to 64 KB with the bytes left in the frame. A chunk with nothing left
// ends the message (ptserver's websockets library sends each message as one frame). This
// also avoids the engine's 1 MB limit on text messages.

#pragma once

#include "CoreMinimal.h"
#include "Link/PtLinkTransport.h"

class IWebSocket;

class FPtWebSocketTransport : public IPtLinkTransport
{
public:
	virtual ~FPtWebSocketTransport() override;

	// IPtLinkTransport
	virtual void Open(const FString& Url) override;
	virtual void SendText(const FString& Text) override;
	virtual void SendBinary(TConstArrayView<uint8> Data) override;
	virtual void Close() override;

	/** Tests (wave E): feed one raw chunk as the engine's socket does, without a socket. */
	void ReceiveRawForTests(const void* Data, SIZE_T Size, SIZE_T BytesRemaining) { HandleRawMessage(Data, Size, BytesRemaining); }
	/** Tests: a smaller limit than PtProtocol::MaxMessageBytes, so a test need not allocate 256 MB. */
	void SetMaxMessageBytesForTests(int64 Bytes) { MaxMessageBytes = Bytes; }

private:
	void HandleConnected();
	void HandleConnectionError(const FString& Error);
	void HandleClosed(int32 StatusCode, const FString& Reason, bool bWasClean);
	void HandleRawMessage(const void* Data, SIZE_T Size, SIZE_T BytesRemaining);
	void Unbind();

	TSharedPtr<IWebSocket> Socket;
	/** The frame being received. */
	TArray<uint8> Partial;
	bool bEnded = false;
	int64 MaxMessageBytes = 0;
};
