#pragma once

#include "CoreMinimal.h"
#include "PlispApi.h"

class AActor;
class FPlispHost;

namespace Plisp
{
	PLISPRUNTIME_API FString ToEdn(plisp* P, plisp_val V);
	/** A string's text, or the EDN of anything else (for logging). */
	PLISPRUNTIME_API FString ToDisplay(plisp* P, plisp_val V);
	PLISPRUNTIME_API plisp_val Str(plisp* P, const FString& S);
	PLISPRUNTIME_API plisp_val Kw(plisp* P, const char* Name);
	PLISPRUNTIME_API plisp_val Doubles(plisp* P, const double* Xs, size_t N);
	/** {:ue/id n} for an object, nil for null. */
	PLISPRUNTIME_API plisp_val ObjectRef(FPlispHost* Sub, UObject* Object);
	/** The object behind {:ue/id n}, or null (nil, a destroyed object, or not an id map). */
	PLISPRUNTIME_API UObject* ToObject(FPlispHost* Sub, plisp_val V);
	/** The actor itself, or a component's owner. */
	PLISPRUNTIME_API AActor* ToActor(FPlispHost* Sub, plisp_val V);

	/** A string's text (empty for anything else). */
	PLISPRUNTIME_API FString ToText(plisp* P, plisp_val V);
	/** A keyword's, symbol's or string's name, without the colon. */
	PLISPRUNTIME_API FString ToName(plisp* P, plisp_val V);
	/** A number as a double, exact decimals and ratios included. */
	PLISPRUNTIME_API bool ReadDouble(plisp* P, plisp_val V, double* X);
	/** A native class by name ("StaticMeshActor") or a Blueprint class by path. */
	PLISPRUNTIME_API UClass* FindClassNamed(const FString& Name);
	/** A property's value (at its value address) as a p'lisp value: structs as maps or vectors, objects as ids. */
	PLISPRUNTIME_API bool ToPlispProp(FPlispHost* Sub, FProperty* Prop, const void* Ptr, plisp_val* Out);

	PLISPRUNTIME_API void RegisterHostFunctions(plisp* P, FPlispHost* Sub);
}
