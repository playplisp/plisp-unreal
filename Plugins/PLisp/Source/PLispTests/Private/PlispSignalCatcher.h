#pragma once

#include "CoreMinimal.h"
#include "PlispComponent.h"
#include "PlispSignalCatcher.generated.h"

/** Counts On p'lisp Signal broadcasts for PLisp.Exports. */
UCLASS()
class UPlispSignalCatcher : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void OnSignal(FName Signal, const FPlispSignalArgs& Args)
	{
		++Count;
		Last = Signal.ToString() + TEXT(" ") + FString::Join(Args.Values, TEXT(" "));
	}

	int32 Count = 0;
	FString Last;
};
