#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "StructUtils/PropertyBag.h"
#include "PlispComponent.generated.h"

/** What one export is in the script, so the game can give it to the script under the right key. */
USTRUCT()
struct PLISPRUNTIME_API FPlispExportInfo
{
	GENERATED_BODY()

	/** The property in Exports ("MaxSpeed"). */
	UPROPERTY()
	FName Prop;
	/** The state key in the script, without the colon ("max-speed"). */
	UPROPERTY()
	FString Key;
	/** The schema's base: "double", "enum", "engine/vector3", "vector:double", ... */
	UPROPERTY()
	FString Kind;
	/** An enum's choices. */
	UPROPERTY()
	TArray<FString> Options;
};

/** A signal's arguments: each as text (a string's own text, a keyword's name, a number), and the object behind each
 *  argument that is one (null for the rest). Read them with the p'lisp Signal functions. */
USTRUCT(BlueprintType)
struct PLISPRUNTIME_API FPlispSignalArgs
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "p'lisp")
	TArray<FString> Values;

	UPROPERTY(BlueprintReadOnly, Category = "p'lisp")
	TArray<TObjectPtr<UObject>> Objects;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPlispSignalEvent, FName, Signal, const FPlispSignalArgs&, Args);

/**
 * Runs one p'lisp namespace on its actor. Add it to any actor in the level (Add Component > p'lisp Script), pick a
 * .plisp file, press Play. It never ticks itself: the subsystem batches every tick (§7).
 */
UCLASS(ClassGroup = (Scripting), DisplayName = "p'lisp Script", meta = (BlueprintSpawnableComponent))
class PLISPRUNTIME_API UPlispComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPlispComponent();

	/** The .plisp file, relative to the project folder (keep scripts in <Project>/Plisp/). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "p'lisp", meta = (RelativeToGameDir, FilePathFilter = "plisp"))
	FFilePath Script;

	/**
	 * The state map this actor starts with, as EDN, for example {:radius 300.0 :speed 2.0}. begin-play gets it as
	 * `state`. Each placed actor can have its own. (Typed fields per export come later, docs/design §6.)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "p'lisp", meta = (MultiLine = true))
	FString State;

	/**
	 * The script's exports: each `(def ^{:export <schema>} name default)` in the file, as a typed field (CADR-0240,
	 * unreal-scripting.md §6). Read from the file without running it, and kept up to date when the file is saved.
	 * Editing a field while playing sets it in that actor's running state.
	 */
	UPROPERTY(EditAnywhere, Category = "p'lisp", meta = (FixedLayout, ShowOnlyInnerProperties))
	FInstancedPropertyBag Exports;

	/** The defaults from the file, to tell a value you set from one the file gave (a new default replaces only
	 *  values you did not change). */
	UPROPERTY()
	FInstancedPropertyBag ExportDefaults;

	UPROPERTY()
	TArray<FPlispExportInfo> ExportInfo;

	/** A script's (ue/emit self :name args...) for a signal it declared with (ue/defsignal :name [...]). */
	UPROPERTY(BlueprintAssignable, Category = "p'lisp")
	FPlispSignalEvent OnPlispSignal;

	/** Call a function of this component's namespace with (self state & args). Args: an EDN vector, read as data. */
	UFUNCTION(BlueprintCallable, Category = "p'lisp")
	void CallScript(const FString& Function, const FString& ArgsEdn);

	/** Listen for the events the script defines a function for (called by the subsystem). */
	void BindEvents(bool bBeginOverlap, bool bEndOverlap, bool bHit);

	int64 PlispId = 0;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
	/** Read the script's exports again if its file changed since the last read (or bForce). Editor worlds only. */
	void RefreshExports(bool bForce = false);
#endif
	virtual void OnRegister() override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UFUNCTION()
	void HandleBeginOverlap(AActor* Self, AActor* Other);
	UFUNCTION()
	void HandleEndOverlap(AActor* Self, AActor* Other);
	UFUNCTION()
	void HandleHit(AActor* Self, AActor* Other, FVector NormalImpulse, const FHitResult& Hit);

	void UnbindEvents();

#if WITH_EDITORONLY_DATA
	FDateTime ExportsStamp;
#endif
};
