#pragma once

#include "CoreMinimal.h"
#include "PlispApi.h"
#include "PlispComponent.h"

/**
 * What the plisp.unreal host functions need from whoever owns a p'lisp instance: the game's instance
 * (UPlispSubsystem, one per game instance) or the editor's (UPlispEditorSubsystem, unreal-scripting.md §13).
 */
class PLISPRUNTIME_API FPlispHost
{
public:
	virtual ~FPlispHost() = default;

	virtual plisp* Instance() const = 0;
	/** The world the host functions act on: the Play world, or the editor's level. */
	virtual UWorld* HostWorld() const = 0;
	/** Show a line (errors in red where there is a screen) and log it. */
	virtual void Say(const FString& Line, bool bError) = 0;
	/** A script's (ue/emit self ...). The editor's instance runs no scripts and ignores it. */
	virtual void QueueSignal(UPlispComponent* Component, FName Signal, FPlispSignalArgs&& Args) {}

	/** Id table (§8): one id per object for the life of the instance; weak, so a destroyed object reads nil. */
	int64 IdOf(UObject* Object)
	{
		if (!Object)
		{
			return 0;
		}
		if (const int64* Id = Ids.Find(Object))
		{
			return *Id;
		}
		const int64 Id = NextId++;
		Objects.Add(Id, Object);
		Ids.Add(Object, Id);
		return Id;
	}

	UObject* ObjectOf(int64 Id) const
	{
		const TWeakObjectPtr<UObject>* W = Objects.Find(Id);
		return W ? W->Get() : nullptr;
	}

	float LastDeltaSeconds = 0.f;

protected:
	TMap<int64, TWeakObjectPtr<UObject>> Objects;
	TMap<TWeakObjectPtr<UObject>, int64> Ids;
	int64 NextId = 1;
};
