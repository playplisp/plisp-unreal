#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "PlispHost.h"
#include "TickableEditorObject.h"
#include "PlispEditorSubsystem.generated.h"

/**
 * The editor's own p'lisp instance (unreal-scripting.md §13): a REPL with no Play running, on nREPL port 7889.
 * Its host functions act on the level open in the editor, (ue/find-all "StaticMeshActor") and the like. It never
 * touches a Play world, and it runs no actor scripts.
 */
UCLASS()
class PLISPEDITOR_API UPlispEditorSubsystem : public UEditorSubsystem, public FTickableEditorObject, public FPlispHost
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableEditorObject
	virtual void Tick(float DeltaTime) override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override { return Repl != nullptr; }
	virtual TStatId GetStatId() const override;

	// FPlispHost
	virtual plisp* Instance() const override { return P; }
	virtual UWorld* HostWorld() const override;
	virtual void Say(const FString& Line, bool bError) override;

	/** Evaluate source text in the editor's instance; the result as EDN. False on an error (in OutEdn). */
	bool Eval(const FString& Source, FString& OutEdn);

	/** The nREPL port, or 0 when it is off. */
	int32 NreplPort() const;

private:
	plisp* P = nullptr;
	plisp_nrepl* Repl = nullptr;
	bool bInEval = false;
};
