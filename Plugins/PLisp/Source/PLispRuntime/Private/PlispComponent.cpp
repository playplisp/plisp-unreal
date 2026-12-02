#include "PlispComponent.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlispExports.h"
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

void UPlispComponent::OnRegister()
{
	Super::OnRegister();
#if WITH_EDITOR
	RefreshExports(false);
#endif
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
	if (UPlispSubsystem* Sub = SubsystemFor(this))
	{
		Sub->CallScript(this, Function, ArgsEdn);
	}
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
static bool InEditorWorld(const UActorComponent* C)
{
	const UWorld* W = C->GetWorld();
	return !C->IsTemplate() && W && W->WorldType == EWorldType::Editor;
}

static bool SameInfo(const TArray<FPlispExportInfo>& A, const TArray<FPlispExportInfo>& B)
{
	if (A.Num() != B.Num())
	{
		return false;
	}
	for (int32 I = 0; I < A.Num(); ++I)
	{
		if (A[I].Prop != B[I].Prop || A[I].Key != B[I].Key || A[I].Kind != B[I].Kind || A[I].Options != B[I].Options)
		{
			return false;
		}
	}
	return true;
}

void UPlispComponent::RefreshExports(bool bForce)
{
	if (!InEditorWorld(this))
	{
		return;
	}
	if (Script.FilePath.IsEmpty())
	{
		if (ExportInfo.Num() > 0 || Exports.IsValid())
		{
			Modify();
			Exports.Reset();
			ExportDefaults.Reset();
			ExportInfo.Reset();
		}
		return;
	}
	const FString Abs = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Script.FilePath);
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*Abs);
	if (!bForce && Stamp == ExportsStamp)
	{
		return;
	}
	ExportsStamp = Stamp;
	FString Src;
	if (!FFileHelper::LoadFileToString(Src, *Abs))
	{
		return;
	}
	FInstancedPropertyBag NewDefaults;
	TArray<FPlispExportInfo> NewInfo;
	TArray<FString> Errors;
	const bool bRead = Plisp::ReadExports(Src, NewDefaults, NewInfo, Errors);
	for (const FString& E : Errors)
	{
		UE_LOG(LogPlisp, Warning, TEXT("%s: %s"), *Script.FilePath, *E);
	}
	if (!bRead)
	{
		return; // keep the current fields and values until the file reads again
	}
	if (SameInfo(NewInfo, ExportInfo) && NewDefaults.Identical(&ExportDefaults, 0)
		&& Exports.GetPropertyBagStruct() == NewDefaults.GetPropertyBagStruct())
	{
		return;
	}
	Modify();

	// The values you changed (under the old layout) stay; the rest follow the file's new defaults.
	TSet<FName> Changed;
	const UPropertyBag* OldStruct = Exports.GetPropertyBagStruct();
	const UPropertyBag* OldDefStruct = ExportDefaults.GetPropertyBagStruct();
	if (OldStruct)
	{
		const uint8* Vals = Exports.GetValue().GetMemory();
		const uint8* Defs = ExportDefaults.GetValue().GetMemory();
		for (const FPropertyBagPropertyDesc& D : OldStruct->GetPropertyDescs())
		{
			const FPropertyBagPropertyDesc* Dd = OldDefStruct ? OldDefStruct->FindPropertyDescByName(D.Name) : nullptr;
			if (!Dd || !Defs || !D.CompatibleType(*Dd)
				|| !D.CachedProperty->Identical(D.CachedProperty->ContainerPtrToValuePtr<void>(Vals), Dd->CachedProperty->ContainerPtrToValuePtr<void>(Defs)))
			{
				Changed.Add(D.Name);
			}
		}
	}
	const UPropertyBag* NewStruct = NewDefaults.GetPropertyBagStruct();
	if (NewStruct)
	{
		Exports.MigrateToNewBagStruct(NewStruct);
		uint8* Vals = Exports.GetMutableValue().GetMemory();
		const uint8* Defs = NewDefaults.GetValue().GetMemory();
		for (const FPropertyBagPropertyDesc& D : NewStruct->GetPropertyDescs())
		{
			const FPropertyBagPropertyDesc* Old = OldStruct ? OldStruct->FindPropertyDescByName(D.Name) : nullptr;
			if (!(Old && Changed.Contains(D.Name) && Old->CompatibleType(D)))
			{
				D.CachedProperty->CopyCompleteValue(D.CachedProperty->ContainerPtrToValuePtr<void>(Vals), D.CachedProperty->ContainerPtrToValuePtr<void>(Defs));
			}
		}
	}
	else
	{
		Exports.Reset();
	}
	ExportDefaults = NewDefaults;
	ExportInfo = NewInfo;
}

void UPlispComponent::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Name = Event.GetMemberPropertyName();
	if (Name == GET_MEMBER_NAME_CHECKED(UPlispComponent, Exports))
	{
		// An enum export takes one of its names; anything else goes back to the file's default.
		for (const FPlispExportInfo& Info : ExportInfo)
		{
			if (Info.Options.Num() > 0 && !Info.Kind.StartsWith(TEXT("vector:")))
			{
				const auto V = Exports.GetValueName(Info.Prop);
				if (V.HasValue() && !Info.Options.Contains(V.GetValue().ToString()))
				{
					const auto D = ExportDefaults.GetValueName(Info.Prop);
					UE_LOG(LogPlisp, Warning, TEXT("%s should be one of %s"), *Info.Prop.ToString(), *FString::Join(Info.Options, TEXT(", ")));
					Exports.SetValueName(Info.Prop, D.HasValue() ? D.GetValue() : FName(*Info.Options[0]));
				}
			}
		}
		// While playing, the running script sees the new values at once (unreal-scripting.md §6).
		if (UPlispSubsystem* Sub = PlispId != 0 ? SubsystemFor(this) : nullptr)
		{
			Sub->PushExports(this);
		}
	}
	if (Name == GET_MEMBER_NAME_CHECKED(UPlispComponent, Script))
	{
		RefreshExports(true);
	}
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
