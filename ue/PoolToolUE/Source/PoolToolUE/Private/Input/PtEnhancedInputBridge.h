// Owner: C8 (input and stroke). Applies mapping contexts to a player controller's
// UEnhancedPlayerInput when the controller has no local player, so there is no
// UEnhancedInputLocalPlayerSubsystem: the automation tests' controllers in FPtTestWorld.
// The game uses the local player's subsystem; both write into the same player input.
// (Enhanced Input's own tests use the same pattern, InputTestFramework.h.)

#pragma once

#include "CoreMinimal.h"
#include "EnhancedInputSubsystemInterface.h"
#include "EnhancedPlayerInput.h"
#include "UObject/Object.h"

#include "PtEnhancedInputBridge.generated.h"

UCLASS(Transient)
class UPtEnhancedInputBridge : public UObject, public IEnhancedInputSubsystemInterface
{
	GENERATED_BODY()

public:
	void Init(UEnhancedPlayerInput* InPlayerInput)
	{
		PlayerInput = InPlayerInput;
	}

	virtual UEnhancedPlayerInput* GetPlayerInput() const override
	{
		return PlayerInput.Get();
	}

protected:
	virtual TMap<TObjectPtr<const UInputAction>, FInjectedInput>& GetContinuouslyInjectedInputs() override
	{
		return ContinuouslyInjectedInputs;
	}

	/** No user settings without a local player. */
	virtual void InitalizeUserSettings() override
	{
	}

private:
	TWeakObjectPtr<UEnhancedPlayerInput> PlayerInput;

	UPROPERTY(Transient)
	TMap<TObjectPtr<const UInputAction>, FInjectedInput> ContinuouslyInjectedInputs;
};
