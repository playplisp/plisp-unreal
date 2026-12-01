#pragma once

#include "CoreMinimal.h"
#include "PlispApi.h"

class UPlispSubsystem;

namespace Plisp
{
	FString ToEdn(plisp* P, plisp_val V);
	/** A string's text, or the EDN of anything else (for logging). */
	FString ToDisplay(plisp* P, plisp_val V);
	plisp_val Str(plisp* P, const FString& S);
	plisp_val Kw(plisp* P, const char* Name);
	plisp_val Doubles(plisp* P, const double* Xs, size_t N);
	/** {:ue/id n} for an object, nil for null. */
	plisp_val ObjectRef(UPlispSubsystem* Sub, UObject* Object);
	/** The object behind {:ue/id n}, or null (nil, a destroyed object, or not an id map). */
	UObject* ToObject(UPlispSubsystem* Sub, plisp_val V);
	/** The actor itself, or a component's owner. */
	AActor* ToActor(UPlispSubsystem* Sub, plisp_val V);

	void RegisterHostFunctions(plisp* P, UPlispSubsystem* Sub);
}
