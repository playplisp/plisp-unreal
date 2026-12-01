#include "PlispComponent.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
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
	UnbindEvents();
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

void UPlispComponent::BindEvents(bool bBeginOverlap, bool bEndOverlap, bool bHit)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	UnbindEvents();
	if (bBeginOverlap)
	{
		Owner->OnActorBeginOverlap.AddUniqueDynamic(this, &UPlispComponent::HandleBeginOverlap);
	}
	if (bEndOverlap)
	{
		Owner->OnActorEndOverlap.AddUniqueDynamic(this, &UPlispComponent::HandleEndOverlap);
	}
	if (bHit)
	{
		Owner->OnActorHit.AddUniqueDynamic(this, &UPlispComponent::HandleHit);
		// Physics hits reach OnActorHit only when the body asks for them ("Simulation Generates Hit Events").
		if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Owner->GetRootComponent()))
		{
			Root->SetNotifyRigidBodyCollision(true);
		}
	}
}

void UPlispComponent::UnbindEvents()
{
	if (AActor* Owner = GetOwner())
	{
		Owner->OnActorBeginOverlap.RemoveDynamic(this, &UPlispComponent::HandleBeginOverlap);
		Owner->OnActorEndOverlap.RemoveDynamic(this, &UPlispComponent::HandleEndOverlap);
		Owner->OnActorHit.RemoveDynamic(this, &UPlispComponent::HandleHit);
	}
}

void UPlispComponent::HandleBeginOverlap(AActor* Self, AActor* Other)
{
	if (UPlispSubsystem* Sub = SubsystemFor(this))
	{
		UPlispSubsystem::FEvent E;
		E.Fn = TEXT("on-begin-overlap");
		E.Other = Other;
		Sub->QueueEvent(this, MoveTemp(E));
	}
}

void UPlispComponent::HandleEndOverlap(AActor* Self, AActor* Other)
{
	if (UPlispSubsystem* Sub = SubsystemFor(this))
	{
		UPlispSubsystem::FEvent E;
		E.Fn = TEXT("on-end-overlap");
		E.Other = Other;
		Sub->QueueEvent(this, MoveTemp(E));
	}
}

void UPlispComponent::HandleHit(AActor* Self, AActor* Other, FVector NormalImpulse, const FHitResult& Hit)
{
	if (UPlispSubsystem* Sub = SubsystemFor(this))
	{
		UPlispSubsystem::FEvent E;
		E.Fn = TEXT("on-hit");
		E.Other = Other;
		E.bHit = true;
		E.Impulse = NormalImpulse;
		E.Location = FVector(Hit.ImpactPoint);
		E.Normal = FVector(Hit.ImpactNormal);
		Sub->QueueEvent(this, MoveTemp(E));
	}
}

#if WITH_EDITOR
void UPlispComponent::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Name = Event.GetMemberPropertyName();
	if (Name == GET_MEMBER_NAME_CHECKED(UPlispComponent, Script) && !Script.FilePath.IsEmpty())
	{
		const FString Abs = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Script.FilePath);
		FString Src;
		if (!FFileHelper::LoadFileToString(Src, *Abs))
		{
			UE_LOG(LogPlisp, Warning, TEXT("%s: cannot read %s"), *GetPathName(), *Abs);
		}
		else if (!Src.Contains(TEXT("(ns ")))
		{
			UE_LOG(LogPlisp, Warning, TEXT("%s: %s has no (ns ...) form, so it will not run"), *GetPathName(), *Script.FilePath);
		}
	}
}
#endif
