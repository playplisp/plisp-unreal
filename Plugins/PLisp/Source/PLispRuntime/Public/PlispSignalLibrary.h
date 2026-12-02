#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PlispComponent.h"
#include "PlispSignalLibrary.generated.h"

/** Read the arguments of a p'lisp signal (the component's On p'lisp Signal event) in Blueprint. */
UCLASS()
class PLISPRUNTIME_API UPlispSignalLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "p'lisp|Signal")
	static int32 SignalArgCount(const FPlispSignalArgs& Args) { return Args.Values.Num(); }

	UFUNCTION(BlueprintPure, Category = "p'lisp|Signal")
	static double SignalArgAsFloat(const FPlispSignalArgs& Args, int32 Index)
	{
		return Args.Values.IsValidIndex(Index) ? FCString::Atod(*Args.Values[Index]) : 0.0;
	}

	UFUNCTION(BlueprintPure, Category = "p'lisp|Signal")
	static int64 SignalArgAsInteger(const FPlispSignalArgs& Args, int32 Index)
	{
		return Args.Values.IsValidIndex(Index) ? FCString::Atoi64(*Args.Values[Index]) : 0;
	}

	UFUNCTION(BlueprintPure, Category = "p'lisp|Signal")
	static bool SignalArgAsBool(const FPlispSignalArgs& Args, int32 Index)
	{
		return Args.Values.IsValidIndex(Index) && Args.Values[Index] != TEXT("false") && Args.Values[Index] != TEXT("nil");
	}

	/** A string's text, a keyword's name without the colon, or anything else as EDN. */
	UFUNCTION(BlueprintPure, Category = "p'lisp|Signal")
	static FString SignalArgAsString(const FPlispSignalArgs& Args, int32 Index)
	{
		return Args.Values.IsValidIndex(Index) ? Args.Values[Index] : FString();
	}

	/** The actor, component or asset the argument names; null if it is not an object. */
	UFUNCTION(BlueprintPure, Category = "p'lisp|Signal")
	static UObject* SignalArgAsObject(const FPlispSignalArgs& Args, int32 Index)
	{
		return Args.Objects.IsValidIndex(Index) ? Args.Objects[Index].Get() : nullptr;
	}
};
