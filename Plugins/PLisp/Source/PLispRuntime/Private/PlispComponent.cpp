#include "PlispComponent.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "PlispSubsystem.h"
#include "PlispValues.h"

static UPlispSubsystem* SubsystemFor(const UActorComponent* C)
{
	const UWorld* World = C->GetWorld();
	return World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UPlispSubsystem>() : nullptr;
}

UPlispComponent::UPlispComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UPlispComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UPlispSubsystem* Sub = SubsystemFor(this))
	{
		Sub->Attach(this);
	}
}

void UPlispComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UPlispSubsystem* Sub = SubsystemFor(this))
	{
		const TCHAR* Name = Reason == EEndPlayReason::Destroyed ? TEXT("destroyed")
			: Reason == EEndPlayReason::LevelTransition ? TEXT("level-transition")
			: Reason == EEndPlayReason::EndPlayInEditor ? TEXT("end-play-in-editor")
			: Reason == EEndPlayReason::RemovedFromWorld ? TEXT("removed-from-world")
			: TEXT("quit");
		Sub->Detach(this, Name);
	}
	Super::EndPlay(Reason);
}

void UPlispComponent::CallScript(const FString& Function, const FString& ArgsEdn)
{
	UPlispSubsystem* Sub = SubsystemFor(this);
	if (!Sub || PlispId == 0)
	{
		return;
	}
	const FString Edn = ArgsEdn.IsEmpty() ? TEXT("[]") : ArgsEdn;
	Sub->Eval(FString::Printf(TEXT("(plisp.unreal.rt/log-errors (plisp.unreal.rt/run %lld \"%s\" %s))"),
		PlispId, *Function.ReplaceCharWithEscapedChar(), *Edn));
}
