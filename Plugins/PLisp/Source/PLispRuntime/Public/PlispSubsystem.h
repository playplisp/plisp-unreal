#pragma once

#include "CoreMinimal.h"
#include "PlispApi.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "PlispSubsystem.generated.h"

class UPlispComponent;

/**
 * One p'lisp instance per game instance (docs/design/unreal-scripting.md §4, §13 in the p'lisp repo): PIE gets a
 * fresh one at each Play. Ticks nREPL once per frame on the game thread, and runs every script's `tick` in one
 * crossing (plisp.unreal.rt/step), not one per actor (§7).
 */
UCLASS()
class PLISPRUNTIME_API UPlispSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override { return P != nullptr; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override;
	virtual UWorld* GetTickableGameObjectWorld() const override { return GetWorld(); }

	/** Evaluate source text; on failure logs and returns false. Result printed as EDN into OutEdn. */
	bool Eval(const FString& Source, FString* OutEdn = nullptr);

	void Attach(UPlispComponent* Component);
	void Detach(UPlispComponent* Component, const TCHAR* Reason);

	/** Id table (§8): one id per object for the life of the instance; weak, so a destroyed object reads nil. */
	int64 IdOf(UObject* Object);
	UObject* ObjectOf(int64 Id) const;

	plisp* Instance() const { return P; }
	float LastDeltaSeconds = 0.f;

	/** Spawn N cubes running a script (default Plisp/bench.plisp; tracer question 2, and the Orbit demo). */
	void StartBench(int32 Count, const FString& ScriptPath = TEXT("Plisp/bench.plisp"));

private:
	bool LoadScript(const FString& AbsPath, FString& OutNs);
	void CheckReloads();
	void RunStep(float DeltaTime);
	void LogErrors(plisp_val Errors);
	FString ErrorText() const;

	plisp* P = nullptr;
	plisp_nrepl* Repl = nullptr;
	plisp_val StepFn = PLISP_NIL;
	plisp_val RunFn = PLISP_NIL;
	plisp_val AddFn = PLISP_NIL;
	plisp_val RemoveFn = PLISP_NIL;
	plisp_val IdKey = PLISP_NIL;

	TMap<int64, TWeakObjectPtr<UObject>> Objects;
	TMap<TWeakObjectPtr<UObject>, int64> Ids;
	int64 NextId = 1;

	struct FScript { FString Ns; FDateTime Stamp; };
	TMap<FString, FScript> Scripts;        // absolute path -> namespace, last load time
	TMap<int64, FString> ComponentNs;      // component id -> namespace
	double NextReloadCheck = 0;

	// Tracer timing (§12 question 2).
	double StepSeconds = 0;
	int32 StepFrames = 0;
	double NextReport = 0;
	int32 PendingBench = 0;
	FString PendingScript = TEXT("Plisp/bench.plisp");
	double QuitAt = 0;
};
