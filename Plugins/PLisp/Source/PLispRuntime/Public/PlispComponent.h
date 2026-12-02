#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "PlispComponent.generated.h"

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

	/** Call a function of this component's namespace with (self state & args). Args: an EDN vector, read as data. */
	UFUNCTION(BlueprintCallable, Category = "p'lisp")
	void CallScript(const FString& Function, const FString& ArgsEdn);

	/** Listen for the events the script defines a function for (called by the subsystem). */
	void BindEvents(bool bBeginOverlap, bool bEndOverlap, bool bHit);

	int64 PlispId = 0;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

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
};
