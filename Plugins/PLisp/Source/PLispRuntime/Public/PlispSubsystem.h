#pragma once

#include "CoreMinimal.h"
#include "PlispApi.h"
#include "PlispComponent.h"
#include "PlispHost.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "PlispSubsystem.generated.h"


/**
 * One p'lisp instance per game instance (docs/design/unreal-scripting.md §4, §13 in the p'lisp repo): PIE gets a
 * fresh one at each Play. Ticks nREPL once per frame on the game thread, and runs every script's `tick` in one
 * crossing (plisp.unreal.rt/step), not one per actor (§7).
 */
UCLASS()
class PLISPRUNTIME_API UPlispSubsystem : public UGameInstanceSubsystem, public FTickableGameObject, public FPlispHost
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

	/**
	 * Evaluate source text; on failure logs and returns false. Result printed as EDN into OutEdn. Then runs what
	 * was queued during the call, unless bFlush is false (loading a script must not attach the next component
	 * before this script is recorded as loaded).
	 */
	bool Eval(const FString& Source, FString* OutEdn = nullptr, bool bFlush = true);

	/**
	 * Attach, detach and events may come from inside p'lisp (a script destroys an actor, or set-location! starts an
	 * overlap). plisp.h refuses plisp_call from inside a host function, so those are queued and run as soon as
	 * p'lisp returns. Outside p'lisp they run at once.
	 */
	void Attach(UPlispComponent* Component);
	void Detach(UPlispComponent* Component, const TCHAR* Reason);

	/** An engine event for a script (on-hit, on-begin-overlap, on-end-overlap). */
	struct FEvent
	{
		FString Fn;
		TWeakObjectPtr<UObject> Other;
		bool bHit = false;
		FVector Impulse = FVector::ZeroVector;
		FVector Location = FVector::ZeroVector;
		FVector Normal = FVector::ZeroVector;
	};
	void QueueEvent(UPlispComponent* Component, FEvent&& Event);

	/** A script's (ue/emit self ...): the component's On p'lisp Signal fires once p'lisp returns. */
	virtual void QueueSignal(UPlispComponent* Component, FName Signal, FPlispSignalArgs&& Args) override;

	/** The Details panel changed a running component's exports: set them in its state. */
	void PushExports(UPlispComponent* Component);

	/** Show a line on screen in PIE and Development builds (errors in red), and in the log. */
	virtual void Say(const FString& Line, bool bError) override;

	/** How many errors this instance has reported (Say with bError), for tests. */
	int32 ErrorCount = 0;

	virtual plisp* Instance() const override { return P; }
	virtual UWorld* HostWorld() const override { return GetWorld(); }
	/** The nREPL port, or 0 when nREPL is off. */
	int32 NreplPort() const;

	/** Spawn N cubes running a script (default Plisp/bench.plisp; tracer question 2, and the Orbit demo). */
	void StartBench(int32 Count, const FString& ScriptPath = TEXT("Plisp/bench.plisp"));

private:
	bool LoadScript(const FString& AbsPath, FString& OutNs);
	void CheckReloads();
	void RunStep(float DeltaTime);
	void LogErrors(plisp_val Errors);
	FString ErrorText() const;
	void AttachNow(UPlispComponent* Component);
	void DetachNow(int64 Id, const FString& Reason);
	void DispatchNow(int64 Id, const FEvent& Event);
	void BindEvents(UPlispComponent* Component, const FString& Ns);
	/** Run what was queued while p'lisp was busy. */
	void Flush();
	bool Busy() const { return Depth > 0; }

	/** How deep we are inside p'lisp (a plisp_call or plisp_eval, or an nREPL poll). */
	int32 Depth = 0;
	struct FDepth
	{
		int32& D;
		explicit FDepth(int32& InD) : D(InD) { ++D; }
		~FDepth() { --D; }
	};

	enum class EOp : uint8 { Attach, Detach, Event, Signal };
	struct FOp
	{
		EOp Kind;
		TWeakObjectPtr<UPlispComponent> Component;
		int64 Id = 0;
		FString Reason;
		FEvent Event;
		FName Signal;
		FPlispSignalArgs SignalArgs; // Objects stay empty while queued: the GC can't see Pending
		TArray<TWeakObjectPtr<UObject>> SignalObjects;
	};
	/** The component's export values as a map {:radius 12.0 ...}, inside the current frame. */
	plisp_val ExportValues(UPlispComponent* Component);
	TArray<FOp> Pending;

	plisp* P = nullptr;
	plisp_nrepl* Repl = nullptr;
	plisp_val StepFn = PLISP_NIL;
	plisp_val RunFn = PLISP_NIL;
	plisp_val AddFn = PLISP_NIL;
	plisp_val RemoveFn = PLISP_NIL;
	plisp_val IdKey = PLISP_NIL;
	plisp_val HandlesFn = PLISP_NIL;
	plisp_val SetExportsFn = PLISP_NIL;
	plisp_val SetExportFn = PLISP_NIL;


	/** bOk false: the last load failed; components that use it wait in Waiting until a save loads it. */
	struct FScript { FString Ns; FDateTime Stamp; bool bOk = false; bool bEverOk = false; };
	TMap<FString, TArray<TWeakObjectPtr<UPlispComponent>>> Waiting; // absolute path -> components
	bool bWroteNreplPort = false;
	/** CallScript from Blueprint: args are read as EDN data, never evaluated. */
	friend class UPlispComponent;
	void CallScript(UPlispComponent* Component, const FString& Function, const FString& ArgsEdn);
	TMap<FString, FScript> Scripts;        // absolute path -> namespace, last load time
	TMap<int64, FString> ComponentNs;      // component id -> namespace
	TMap<int64, TWeakObjectPtr<UPlispComponent>> Components;
	double NextReloadCheck = 0;

	// Tracer timing (§12 question 2).
	double StepSeconds = 0;
	int32 StepFrames = 0;
	double NextReport = 0;
	int32 PendingBench = 0;
	FString PendingScript = TEXT("Plisp/bench.plisp");
	double QuitAfter = 0; // -PlispQuitAfter=<s>, counted from the first frame of play
	double QuitAt = 0;
	bool bSceneStarted = false;
	void StartScene();
};
