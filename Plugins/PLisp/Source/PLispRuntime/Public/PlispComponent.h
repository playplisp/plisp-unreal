#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "PlispComponent.generated.h"

/** Runs one p'lisp namespace on its actor. It never ticks itself: the subsystem batches every tick (§7). */
UCLASS(ClassGroup = (Scripting), meta = (BlueprintSpawnableComponent))
class PLISPRUNTIME_API UPlispComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPlispComponent();

	/** The .plisp file, relative to the project folder (the tracer keeps scripts in <Project>/Plisp/). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "p'lisp", meta = (RelativeToGameDir, FilePathFilter = "plisp"))
	FFilePath Script;

	/** Call a function of this component's namespace with (self state & args); args as EDN text. */
	UFUNCTION(BlueprintCallable, Category = "p'lisp")
	void CallScript(const FString& Function, const FString& ArgsEdn);

	int64 PlispId = 0;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
};
